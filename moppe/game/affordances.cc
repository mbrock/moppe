// One reckoning of what each button does just now (affordances.hh).

#include <moppe/game/affordances.hh>
#include <moppe/game/crane_truck.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/lunar_realm.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_ride.hh>

#include <moppe/game/bus.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/companion.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/harvester_render.hh>
#include <moppe/game/input_frame.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/sling.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/world_ground.hh>
#include <moppe/shared/fishing.hh>

#include <algorithm>
#include <array>
#include <stdexcept>

namespace moppe::game {
  std::optional<WheelAction::Kind> winter_gear (const GameSession& session,
                                                const WorldGround& ground) {
    if (session.logic ().m_on_moon || !session.can_mount_pogo ())
      return std::nullopt;
    const auto& walker = session.walker ();
    if (walker.on_runners ())
      return WheelAction::boots;
    if (walker.can_skate (ground.surface ()))
      return WheelAction::skates;
    if (walker.can_ski (ground.surface (),
                        ground.snow_cover (plan (walker.position ()))))
      return WheelAction::skis;
    return std::nullopt;
  }

  namespace {
    // Kept in a namespace of its own: the engine is a unity build.
    namespace affording {
      using Verb = Affordance::Verb;

      void drop_harvester_log (HarvesterEquip& equip,
                               const map::SurfaceGeometry& terrain,
                               const position_t& where,
                               const direction_t& axis,
                               const CarriedTree& tree) {
        const plan_position_t spot = plan (where);
        const meters_t gy = terrain::surface_elevation_value (
                              spatial::sample<terrain::surface_elevation> (
                                terrain, at_height (spot, 0.0f * u::m))) *
                            u::m;
        const meters_t rad =
          std::clamp (tree.radius, 0.14f * u::m, 0.26f * u::m);
        const Vec3 flat (
          direction_value (axis)[0], 0.0f, direction_value (axis)[2]);
        const direction_t flat_axis =
          length2 (flat) > 1e-4f ? unit_direction (normalized (flat))
                                 : unit_direction (Vec3 (1.0f, 0.0f, 0.0f));
        equip.ground_logs.push_back (GroundLog {
          .centre = at_height (spot, gy + rad),
          .axis = flat_axis,
          .length = std::clamp (tree.length, 3.6f * u::m, 5.4f * u::m),
          .radius = rad,
          .species = tree.species,
        });
        if (equip.ground_logs.size () > 64)
          equip.ground_logs.erase (equip.ground_logs.begin ());
      }

      // The fire key: a beacon at hand, else the fire beside the walker,
      // else a new one. It is prompted only for a beacon that would light
      // and beside a hung hammock with no fire laid yet.
      Affordance the_fire (const GameSession& session,
                           const Surroundings& around) {
        const GameLogicState& logic = session.logic ();
        const Camp& camp = logic.m_camp;
        if (const std::optional<std::size_t> beacon =
              beacon_at_hand (session, around)) {
          const bool lit = logic.m_beacons[*beacon].burning ();
          const bool theirs = their_beacon (logic, *beacon);
          return { .verb = Verb::tend_beacon,
                   .button = Button::fire,
                   .prompted = !lit && !theirs,
                   .refused = !lit && theirs,
                   .object = static_cast<std::uint32_t> (*beacon) };
        }
        if (beside_fire (session) && !around.hearth_aim)
          return { .verb = Verb::douse_fire,
                   .button = Button::fire,
                   .prompted = false };
        const bool camping =
          camp.hung && !hearth_laid (camp) &&
          hammock_distance (camp.hammock, session.walker ().position ()) <
            12.0f * u::m;
        return { .verb = Verb::light_fire,
                 .button = Button::fire,
                 .prompted = camping,
                 .refused = !fire_place (session, around) };
      }

      // What the walker's hands reach for, or the angler's at a boat's
      // helm: the line, a mushroom, supper, the hammock, an egg, the
      // fire, and a cast.
      void by_hand (Affordances& list,
                    const GameSession& session,
                    const Surroundings& around) {
        const GameLogicState& logic = session.logic ();
        const Line& line = logic.m_fishing.line;
        const bool on_foot = logic.m_doing == Doing::on_foot ();
        const bool afloat = logic.m_doing == Doing::driving (Machine::boat);
        const bool angling = angler (session).has_value ();

        // While a line is out the use key is its own.
        if (angling && line_out (line) && line.from_boat == afloat) {
          const bool shown = line.phase == Line::Phase::waiting ||
                             line.phase == Line::Phase::biting ||
                             line.phase == Line::Phase::playing;
          using M = Affordance::Moment;
          list.offer ({ .verb = Verb::tend_line,
                        .button = Button::use,
                        .prompted = shown,
                        .object = line.casts,
                        .moment = line.phase == Line::Phase::waiting ? M::wind
                                  : line.phase == Line::Phase::biting
                                    ? M::strike
                                    : M::busy });
          return;
        }

        if (on_foot && around.pier && repair::offer (list, session, around))
          return;

        // The pan takes precedence over plants growing through the fire.
        // Leave warnings for fly agarics until we've checked every usable
        // object. A red cap beside a hammock used to lock its owner out.
        const Supper supper =
          on_foot ? supper_at_hand (session, around) : Supper::none;
        if (on_foot && riga::offer (list, session, around)) {
          if (supper != Supper::none)
            list.prefer (cooking_offer (supper));
          return;
        }
        const auto cap = supper == Supper::none
                           ? mushroom_at_hand (session, around)
                           : std::nullopt;
        const bool mushroom =
          cap && mushroom_edible (around.mushrooms->site (*cap).kind);
        const std::optional<std::size_t> nest =
          on_foot && !mushroom ? egg_at_hand (session, around) : std::nullopt;
        const bool by_hammock = on_foot && beside_hammock (session);
        const std::optional<PlaceRest> bench =
          on_foot && !mushroom && !by_hammock ? bench_at_hand (session, around)
                                              : std::nullopt;
        const std::optional<PlaceRest> shelter =
          on_foot && !mushroom && !by_hammock && !bench
            ? shelter_at_hand (session, around)
            : std::nullopt;
        const std::optional<std::size_t> kiosk =
          on_foot && !mushroom && !by_hammock && !bench && !shelter
            ? kiosk_at_hand (session, around)
            : std::nullopt;
        const std::optional<ComputerStationKind> computer =
          on_foot && !mushroom && !by_hammock && !bench && !shelter && !kiosk
            ? computer_at_hand (session, around)
            : std::nullopt;

        if (mushroom)
          list.offer (
            { .verb = Verb::pick, .button = Button::use, .object = *cap });
        if (supper != Supper::none)
          list.offer (cooking_offer (supper));
        if (on_foot) {
          // The camp's prompts, one at a time: a beacon to light, the
          // hammock to lie in or to hang, a fire to light by it.
          const Affordance fire = the_fire (session, around);
          const bool beacon = fire.verb == Verb::tend_beacon && fire.prompted;
          if (beacon)
            list.offer (fire);
          // A cap still wins the E press. A deliberate click on the
          // fabric can settle the hiker even with mushrooms underneath.
          if (by_hammock)
            list.offer ({ .verb = Verb::lie_down,
                          .button = Button::use,
                          .prompted = !beacon && !mushroom });
          if (bench)
            list.offer ({ .verb = Verb::sit_bench,
                          .button = Button::use,
                          .prompted = !beacon });
          if (shelter)
            list.offer ({ .verb = Verb::rest_shelter,
                          .button = Button::use,
                          .prompted = !beacon,
                          .object = shelter->cottage ? 1u : 0u });
          if (kiosk)
            list.offer ({ .verb = Verb::read_kiosk,
                          .button = Button::use,
                          .prompted = !beacon,
                          .object = static_cast<std::uint32_t> (*kiosk) });
          if (computer)
            list.offer ({
              .verb = *computer == ComputerStationKind::radar
                        ? Verb::use_radar
                        : Verb::use_computer,
              .button = Button::use,
              .prompted = !beacon,
            });
          if (around.scoop_aim) {
            if (logic.m_canteen.state == Canteen::State::empty &&
                drinking_water_at_hand (session, around))
              list.offer ({ .verb = Verb::take_water });
          } else if (by_hammock)
            list.offer ({ .verb = Verb::take_down_hammock,
                          .button = Button::hammock,
                          .prompted = false });
          else if (around.hammock_aim) {
            // A deliberate pair choice is independent of which camp
            // action currently owns R, including a filled canteen.
            if (!logic.m_camp.hung && hammock_in_reach (session, around))
              list.offer ({ .verb = Verb::hang_hammock });
          } else if (logic.m_canteen.state == Canteen::State::raw)
            list.offer ({ .verb = Verb::filter_water,
                          .button = Button::hammock,
                          .prompted = !beacon });
          else if (logic.m_canteen.state == Canteen::State::filtered)
            list.offer ({ .verb = Verb::drink_water,
                          .button = Button::hammock,
                          .prompted = !beacon });
          else if (logic.m_hammock_at_hand)
            list.offer ({ .verb = Verb::hang_hammock,
                          .button = Button::hammock,
                          .prompted = !beacon });
          else if (logic.m_canteen.state == Canteen::State::empty &&
                   drinking_water_at_hand (session, around))
            list.offer ({ .verb = Verb::take_water,
                          .button = Button::hammock,
                          .prompted = !beacon });
          if (!beacon)
            list.offer (fire);
        }
        if (nest)
          list.offer ({ .verb = Verb::take_egg,
                        .button = Button::use,
                        .refused = logic.m_basket.eggs >= basket_holds_eggs,
                        .object = static_cast<std::uint32_t> (*nest) });

        // A line goes out where there is nothing nearer to do.
        const bool free_hands =
          afloat ? boat_drifting (session, around)
                 : on_foot && !mushroom && !nest && supper == Supper::none &&
                     !by_hammock && !bench && !shelter && !kiosk && !computer;
        if (angling && !line_out (line) &&
            (free_hands || (on_foot && around.cast_aim)) &&
            water_ahead (session, around))
          list.offer ({ .verb = Verb::cast, .button = Button::use });
        else if (free_hands && cap)
          list.offer ({ .verb = Verb::pick,
                        .button = Button::use,
                        .refused = true,
                        .object = *cap });
      }

      std::optional<std::size_t> by_bus_door (const GameSession& session,
                                              const Surroundings& around) {
        if (!around.bus || !around.places ||
            session.logic ().m_doing != Doing::on_foot ())
          return {};
        return bus_at_hand (*around.bus,
                            session.walker ().position (),
                            bus_time (session.logic ()),
                            around.places->period);
      }

      Affordance passenger_offer (const GameLogicState& logic,
                                  const BusLine& line) {
        using M = Affordance::Moment;
        const auto pose = line.bus_at (logic.m_bus, bus_time (logic));
        // While standing, next_stop names the stop under the door.
        const auto stop = pose ? pose->next_stop : line.stops ().size ();
        return { .verb = line.ferry ()     ? Verb::leave_ferry
                         : line.railway () ? Verb::leave_train
                                           : Verb::leave_bus,
                 .button = Button::mount,
                 .object = static_cast<std::uint32_t> (stop),
                 .moment = !pose || pose->at_stop ? M::step_down
                           : logic.m_bus_alight   ? M::stay_on
                                                  : M::request_stop };
      }

      std::optional<Affordance> at_station (const GameSession& session,
                                            const Surroundings& around,
                                            const BusLine& line) {
        const auto& logic = session.logic ();
        if (logic.m_doing != Doing::on_foot ())
          return {};
        const auto feet = session.walker ().position ();
        const auto stop =
          bus_stop_near (line, feet, 4.5f * u::m, line.period ());
        if (!stop)
          return {};
        const auto due = line.passenger_due (*stop, logic, around.day_pace);
        if (due.service == BusDue::Service::closed)
          return {};
        if (auto vehicle =
              bus_at_hand (line, feet, bus_time (logic), line.period ()))
          return Affordance { .verb = line.ferry () ? Verb::board_ferry
                                                    : Verb::board_train,
                              .button = Button::mount,
                              .object = static_cast<std::uint32_t> (*vehicle) };
        // Keep the jetty prompt ahead of fishing during final approach.
        if (!around.companions.empty () ||
            (!line.ferry () && due.wait <= 5.0 * si::second))
          return {};
        return Affordance { .verb = line.ferry () ? Verb::wait_ferry
                                                  : Verb::wait_train,
                            .button = Button::mount,
                            .object = static_cast<std::uint32_t> (*stop) };
      }

      // What the machines afford.
      void with_machines (Affordances& list,
                          const GameSession& session,
                          const map::SurfaceGeometry& terrain,
                          const Surroundings* around) {
        const GameLogicState& logic = session.logic ();
        const Doing doing = logic.m_doing;
        // The glider, from either key: let the bike go from under it, or
        // open it over the airborne bike.
        if (session.can_drop_bike ()) {
          list.offer ({ .verb = Verb::drop_bike, .button = Button::use });
          list.offer ({ .verb = Verb::drop_bike,
                        .button = Button::mount,
                        .prompted = false });
        }
        // The parachute: open from freefall or a high pogo bounce, or cut
        // away while under canopy to freefall again.
        if (session.can_deploy_parachute (terrain))
          list.offer (
            { .verb = Verb::deploy_parachute, .button = Button::use });
        if (doing == Doing::parachuting ()) {
          list.offer ({ .verb = Verb::cut_parachute,
                        .button = Button::mount,
                        .prompted = false });
          list.offer ({ .verb = Verb::cut_parachute,
                        .button = Button::use,
                        .prompted = false });
        }
        if (doing == Doing::driving (Machine::helicopter)) {
          // The mount key lets a load go first, else hooks one on, and
          // otherwise lets the pilot step or jump out (even mid-air!).
          if (logic.m_sling.hooked) {
            list.offer ({ .verb = Verb::let_load_go,
                          .button = Button::mount,
                          // Prompted only once it hangs near the ground,
                          // though it falls from any height.
                          .prompted = session.helicopter ().altitude () <
                                      sling_hang + 4.0f * u::m,
                          .machine = logic.m_sling.load });
          } else {
            if (const std::optional<Machine> under =
                  session.hook_within_reach ())
              list.offer ({ .verb = Verb::hook,
                            .button = Button::mount,
                            .machine = *under });
            // Firefighting water bucket on the belly hook (E deploys or drops
            // water; R deploys or stows the bucket).
            if (!logic.m_heli_bucket) {
              list.offer ({ .verb = Verb::deploy_bucket,
                            .button = Button::use,
                            .prompted = false });
              list.offer ({ .verb = Verb::deploy_bucket,
                            .button = Button::hammock,
                            .prompted = false });
            } else {
              if (logic.m_heli_bucket_fill > 0.03f * proportion[one] ||
                  logic.m_heli_bucket_dumping)
                list.offer ({ .verb = Verb::drop_water,
                              .button = Button::use,
                              .prompted = false });
              list.offer ({ .verb = Verb::stow_bucket,
                            .button = Button::hammock,
                            .prompted = false });
            }
          }
        }
        if (doing == Doing::driving (Machine::crane_truck)) {
          const CraneTruckEquip& crane = logic.m_equip.crane_truck;
          if (crane.load) {
            // Prompted once it stands on the ground and the rope is slack.
            list.offer ({ .verb = Verb::let_load_go,
                          .button = Button::mount,
                          .prompted = crane.stretch <= 0.0f * u::m,
                          .machine = *crane.load });
          } else if (const auto beside = crane_load_within_reach (session)) {
            if (crane_can_lift (session, *beside))
              list.offer ({ .verb = Verb::hook,
                            .button = Button::mount,
                            .machine = *beside });
            else
              // Only said: the mount key still climbs down.
              list.offer (
                { .verb = Verb::hook, .refused = true, .machine = *beside });
          }
          if (crane.working ()) {
            if (crane.rigged)
              list.offer ({ .verb = Verb::crane_lower,
                            .button = Button::use,
                            .prompted = false });
            if (crane.rigged || !crane.load)
              list.offer ({ .verb = Verb::crane_pack_up,
                            .button = Button::hammock,
                            .prompted = false });
          } else {
            if (can_set_up_crane (session))
              list.offer ({ .verb = Verb::crane_set_up,
                            .button = Button::use,
                            .prompted = false });
            list.offer ({ .verb = Verb::toggle_lights,
                          .button = Button::hammock,
                          .prompted = false,
                          .machine = Machine::crane_truck });
          }
        }
        if (doing == Doing::driving (Machine::harvester)) {
          const HarvesterEquip& hv = logic.m_equip.harvester;
          if (hv.held_tree) {
            list.offer ({ .verb = Verb::harvester_load,
                          .button = Button::use,
                          .prompted = false,
                          .machine = Machine::harvester });
          } else {
            list.offer ({ .verb = Verb::harvester_cut,
                          .button = Button::use,
                          .prompted = false,
                          .machine = Machine::harvester });
          }
          if (hv.held_tree || !hv.bunk_logs.empty ()) {
            list.offer ({ .verb = Verb::harvester_drop,
                          .button = Button::fire,
                          .prompted = false,
                          .machine = Machine::harvester });
          }
          list.offer ({ .verb = Verb::toggle_lights,
                        .button = Button::hammock,
                        .prompted = false,
                        .machine = Machine::harvester });
        }
        if (doing == Doing::driving (Machine::school_bus))
          list.offer ({ .verb = Verb::toggle_lights,
                        .button = Button::hammock,
                        .prompted = false,
                        .machine = Machine::school_bus });
        struct EquipBinding {
          Machine machine;
          Verb use;
          Verb hammock;
        };
        static constexpr EquipBinding equip_bindings[] = {
          { Machine::fire_truck, Verb::water_cannon, Verb::toggle_lights },
          { Machine::rally_car, Verb::rally_turbo, Verb::toggle_lights },
          { Machine::garbage_truck,
            Verb::garbage_compact,
            Verb::toggle_lights },
          { Machine::timber_truck, Verb::timber_crane, Verb::toggle_lights },
          { Machine::plane, Verb::plane_smoke, Verb::toggle_lights },
          { Machine::police_car, Verb::police_beacons, Verb::toggle_lights },
          { Machine::monster_truck, Verb::monster_nitro, Verb::toggle_lights },
          { Machine::ice_cream_truck,
            Verb::ice_cream_party,
            Verb::toggle_lights },
          { Machine::nasa_shuttle, Verb::shuttle_burn, Verb::shuttle_bay },
        };
        if (const std::optional<Machine> driven = driven_machine (doing)) {
          for (const EquipBinding& b : equip_bindings) {
            if (b.machine != *driven)
              continue;
            list.offer ({ .verb = b.use,
                          .button = Button::use,
                          .prompted = false,
                          .machine = b.machine });
            list.offer ({ .verb = b.hammock,
                          .button = Button::hammock,
                          .prompted = false,
                          .machine = b.machine });
            if (b.machine == Machine::nasa_shuttle && !logic.m_on_moon) {
              list.offer ({ .verb = Verb::shuttle_chute,
                            .button = Button::fire,
                            .prompted = false,
                            .machine = Machine::nasa_shuttle });
              if (y_of (session.nasa_shuttle ().position ()) <
                  LunarRealm::earth_tli_prompt_altitude) {
                list.offer ({ .verb = Verb::shuttle_chute,
                              .button = Button::pogo,
                              .prompted = false,
                              .machine = Machine::nasa_shuttle });
              }
            }
            break;
          }
        }
        if (session.can_deploy_glider (terrain)) {
          list.offer ({ .verb = Verb::deploy_glider, .button = Button::use });
        }
        if (around) {
          for (const auto* service : { around->rail, around->ferry }) {
            if (!service || service->empty ())
              continue;
            const auto& line = *service;
            const bool ferry = line.ferry ();
            if (doing ==
                (ferry ? Doing::on_the_ferry () : Doing::on_the_train ()))
              list.offer (passenger_offer (logic, line));
            else if (auto offer = at_station (session, *around, line)) {
              if (ferry)
                list.prefer (*offer);
              else
                list.offer (*offer);
            }
          }
          if (const auto bus = by_bus_door (session, *around))
            list.offer ({ .verb = Verb::board_bus,
                          .button = Button::mount,
                          .object = static_cast<std::uint32_t> (*bus) });
          else if (around->bus && around->places &&
                   doing == Doing::on_the_bus ())
            list.offer (passenger_offer (logic, *around->bus));
        }
        if (doing == Doing::on_foot ()) {
          if (const std::optional<SeatTarget> seat =
                around ? seat_within_reach (session, around->companions)
                       : std::nullopt)
            list.offer ({ .verb = Verb::ride_along,
                          .button = Button::mount,
                          .machine = seat->machine,
                          .peer = seat->player });
          if (const std::optional<Machine> stuck = session.haul_within_reach ())
            list.offer ({ .verb = Verb::haul,
                          .button = Button::mount,
                          .machine = *stuck });
          if (const std::optional<Machine> reach =
                session.mount_within_reach ())
            list.offer ({ .verb = Verb::take,
                          .button = Button::mount,
                          .refused = !session.unlocked (*reach),
                          .machine = *reach });
        }
        if (const std::optional<Machine> driven = driven_machine (doing))
          list.offer ({ .verb = Verb::step_out,
                        .button = Button::mount,
                        .prompted = false,
                        .machine = *driven });
        // The pogo stick: always carried on foot; B gets on, B or F steps off.
        if (doing == Doing::pogoing ()) {
          list.offer ({ .verb = Verb::dismount_pogo,
                        .button = Button::pogo,
                        .prompted = false });
          list.offer ({ .verb = Verb::dismount_pogo,
                        .button = Button::mount,
                        .prompted = false });
        } else if (session.can_mount_pogo ()) {
          list.offer ({ .verb = Verb::mount_pogo,
                        .button = Button::pogo,
                        .prompted = false });
        }
        if (session.stuck ())
          list.offer ({ .verb = Verb::stuck });
      }
    }
  }

  Affordance cooking_offer (Supper supper) {
    using M = Affordance::Moment;
    const auto step = supper == Supper::turn        ? M::turn
                      : supper == Supper::frying    ? M::busy
                      : supper == Supper::eat       ? M::eat
                      : supper == Supper::eat_burnt ? M::burnt
                                                    : M::ordinary;
    return { .verb = Affordance::Verb::cook,
             .button = Button::use,
             .refused = supper == Supper::frying || supper == Supper::none,
             .moment = step };
  }

  void Affordances::offer (Affordance action) {
    m_actions.push_back (action);
  }

  void Affordances::prefer (Affordance action) {
    offer (action);
    auto last = m_actions.end ();
    std::rotate (m_actions.begin (), last - 1, last);
  }

  std::optional<Affordance> Affordances::prompt () const {
    for (const auto& action : *this)
      if (action.prompted)
        return action;
    return {};
  }

  std::optional<Affordance> Affordances::for_button (Button button) const {
    for (const auto& action : *this)
      if (action.button == button)
        return action;
    // With nothing of its own to do, the mount key picks too, for a
    // touch screen's single button.
    if (button == Button::mount)
      for (const auto& action : *this)
        if (action.verb == Affordance::Verb::pick ||
            action.verb == Affordance::Verb::take_egg)
          return action;
    return {};
  }

  std::optional<Affordance>
  Affordances::matching (const Affordance& seen) const {
    for (const auto& action : *this)
      if (action.same_offer (seen))
        return action;
    return {};
  }

  Affordances affordances (const GameSession& session,
                           const map::SurfaceGeometry& terrain,
                           const Surroundings* around) {
    Affordances list;
    using Verb = Affordance::Verb;
    const GameLogicState& logic = session.logic ();
    if (logic.m_sand.active || logic.m_riga.yard.sliding ||
        logic.m_riga.water.gesture)
      return list;
    if (logic.m_riga.yard.pushing || logic.m_riga.water.carrying ()) {
      if (around)
        riga::offer (list, session, *around);
      return list;
    }
    // Lying in the hammock, either key gets up, once settled in.
    if (logic.m_doing == Doing::on_foot () && logic.m_camp.resting) {
      const bool settled =
        logic.m_total_time - logic.m_camp.rest_time > 0.8 * si::second;
      if (around && settled)
        market::offer_portion (list, session, *around);
      if (around && !riga::offer (list, session, *around) &&
          can_steam_stones (session))
        list.offer ({ .verb = Verb::steam_stones, .button = Button::fire });
      list.offer (
        { .verb = Verb::get_up, .button = Button::use, .refused = !settled });
      list.offer ({ .verb = Verb::get_up,
                    .button = Button::mount,
                    .prompted = false,
                    .refused = !settled });
      return list;
    }
    if (const std::optional<Machine> held = session.hauling ())
      list.offer ({ .verb = Verb::let_go_rope,
                    .button = Button::mount,
                    .machine = *held });
    if (session.holding_fire_hose ()) {
      list.offer ({ .verb = Verb::drop_hose,
                    .button = Button::hammock,
                    .prompted = false });
    } else {
      if (session.can_take_fire_hose ())
        list.offer (
          { .verb = Verb::take_hose, .button = Button::use, .prompted = true });
      if (session.can_load_jeep_in_pickup ())
        list.offer ({ .verb = Verb::load_jeep_in_pickup,
                      .button = Button::use,
                      .prompted = true,
                      .machine = Machine::jeep });
      if (session.can_unload_jeep_from_pickup ()) {
        const bool driving_pickup =
          logic.m_doing == Doing::driving (Machine::pickup);
        const speed_t spd =
          length (velocity_value (session.pickup ().velocity ())) *
          (u::m / u::s);
        list.offer ({ .verb = Verb::unload_jeep_from_pickup,
                      .button = Button::use,
                      .prompted = !driving_pickup || spd < 3.5f * (u::m / u::s),
                      .machine = Machine::jeep });
      }
      if (around && !(logic.m_doing == Doing::on_foot () &&
                      session.walker ().swimming ()))
        affording::by_hand (list, session, *around);
    }
    if (around) {
      market::offer_ride (list, session, *around);
      market::offer_portion (list, session, *around);
      if (logic.m_doing == Doing::on_market_run ())
        return list;
    }
    affording::with_machines (list, session, terrain, around);
    return list;
  }

  void perform (GameSession& session,
                const map::SurfaceGeometry& terrain,
                const Surroundings* around,
                const Affordance& a) {
    using Verb = Affordance::Verb;
    switch (a.verb) {
    case Verb::let_go_rope:
      let_go_rope (session);
      return;
    case Verb::tend_line:
      tend_line_by_hand (session);
      return;
    case Verb::pick:
      pick (session, *around, a.object);
      return;
    case Verb::take_egg:
      take_egg (session, a.object);
      return;
    case Verb::cook:
      cook (session, *around);
      return;
    case Verb::get_up:
      get_up (session);
      return;
    case Verb::steam_stones:
      steam_stones (session);
      return;
    case Verb::visit_riga:
      if (around)
        riga::perform (session, *around, a);
      return;
    case Verb::lift_plank:
    case Verb::lower_plank:
    case Verb::load_plank:
    case Verb::unload_plank:
    case Verb::return_plank:
    case Verb::mend_pier:
      if (around)
        repair::perform (session, *around, a);
      return;
    case Verb::lie_down:
      lie_down (session);
      return;
    case Verb::sit_bench: {
      if (!around)
        return;
      const auto spot = bench_at_hand (session, *around);
      if (!spot)
        return;
      sit_bench (session, *spot);
      // A seat beside a garden walk faces the baskets. Start with
      // the hands in view and leave subsequent looks to the guest.
      auto& camp = session.logic ().m_camp;
      const auto* places = around->places;
      if (camp.rest_progress == proportion_t {} && places && places->market &&
          places->market->garden_seat (spot->seat, places->period))
        camp.gaze_pitch = -.19f * inclination[u::rad];
      return;
    }
    case Verb::rest_shelter:
      if (around)
        if (const std::optional<PlaceRest> spot =
              shelter_at_hand (session, *around);
            spot && spot->cottage == (a.object != 0))
          rest_shelter (session, *spot);
      return;
    case Verb::read_kiosk:
      read_kiosk (session);
      return;
    case Verb::use_computer:
      use_computer (session, ComputerStationKind::coding);
      return;
    case Verb::use_radar:
      use_computer (session, ComputerStationKind::radar);
      return;
    case Verb::hang_hammock:
      hang_hammock (session, *around);
      return;
    case Verb::take_down_hammock:
      take_down_hammock (session);
      return;
    case Verb::tend_beacon:
      tend_beacon (session, *around, a.object);
      return;
    case Verb::light_fire:
      if (const std::optional<position_t> hearth =
            fire_place (session, *around))
        light_fire (session, *hearth);
      return;
    case Verb::douse_fire:
      douse_fire (session);
      return;
    case Verb::cast:
      cast (session, *around);
      return;
    case Verb::take_water:
      take_water (session, *around);
      return;
    case Verb::filter_water:
      filter_water (session);
      return;
    case Verb::drink_water:
      drink_water (session);
      return;
    case Verb::mount_pogo:
      mount_pogo (session);
      return;
    case Verb::dismount_pogo:
      dismount_pogo (session);
      return;
    case Verb::deploy_parachute:
      deploy_parachute (session, terrain);
      return;
    case Verb::cut_parachute:
      cut_parachute (session);
      return;
    case Verb::take_hose:
      take_fire_hose (session);
      return;
    case Verb::drop_hose:
      drop_fire_hose (session);
      return;
    case Verb::load_jeep_in_pickup:
      load_jeep_in_pickup (session);
      return;
    case Verb::unload_jeep_from_pickup:
      unload_jeep_from_pickup (session, terrain);
      return;
    case Verb::drop_bike:
      drop_bike (session);
      return;
    case Verb::deploy_glider:
      deploy_glider (session, terrain);
      return;
    case Verb::let_load_go:
      let_load_go (session);
      return;
    case Verb::hook:
      if (session.logic ().m_doing == Doing::driving (Machine::crane_truck))
        hook_crane_load (session, a.machine);
      else
        hook_load (session, a.machine);
      return;
    case Verb::crane_set_up:
      session.logic ().m_equip.crane_truck.rigged = true;
      return;
    case Verb::crane_pack_up: {
      auto& crane = session.logic ().m_equip.crane_truck;
      if (crane.rigged)
        crane.rigged = false;
      else if (!crane.load)
        fold_crane (session);
      return;
    }
    case Verb::deploy_bucket:
      deploy_heli_bucket (session);
      return;
    case Verb::stow_bucket:
      stow_heli_bucket (session);
      return;
    case Verb::drop_water:
      toggle_heli_bucket_dump (session);
      return;
    case Verb::water_cannon:
    case Verb::harvester_cut:
    case Verb::rally_turbo:
    case Verb::garbage_compact:
    case Verb::timber_crane:
    case Verb::crane_lower:
    case Verb::plane_smoke:
    case Verb::monster_nitro:
    case Verb::ice_cream_party:
    case Verb::shuttle_burn:
      // Continuous hold actions driven by InputFrame::use_held in
      // step_vehicle_equipment.
      return;
    case Verb::shuttle_bay:
      session.logic ().m_equip.nasa_shuttle.bay_doors_open =
        !session.logic ().m_equip.nasa_shuttle.bay_doors_open;
      return;
    case Verb::shuttle_chute: {
      if (session.logic ().m_on_moon)
        return;
      NasaShuttleEquip& equip = session.logic ().m_equip.nasa_shuttle;
      equip.chute_deployed = !equip.chute_deployed;
      equip.chute_stopped_time = 0.0f * u::s;
      if (equip.chute_deployed) {
        const mov::Helicopter& orbiter = session.nasa_shuttle ();
        const bool low =
          orbiter.grounded () || orbiter.altitude () <= 2.5f * u::m;
        equip.chute_trail = (low ? 1.0f : 0.0f) * proportion[one];
      }
      return;
    }
    case Verb::police_beacons:
      session.logic ().m_equip.police_car.beacons =
        !session.logic ().m_equip.police_car.beacons;
      return;
    case Verb::toggle_lights:
      switch (a.machine) {
      case Machine::school_bus:
        session.logic ().m_equip.school_bus_lights =
          !session.logic ().m_equip.school_bus_lights;
        return;
      case Machine::crane_truck:
        session.logic ().m_equip.crane_truck.lights_on =
          !session.logic ().m_equip.crane_truck.lights_on;
        return;
      case Machine::fire_truck:
        session.logic ().m_equip.fire_truck.lights_on =
          !session.logic ().m_equip.fire_truck.lights_on;
        return;
      case Machine::harvester:
        session.logic ().m_equip.harvester.lights_on =
          !session.logic ().m_equip.harvester.lights_on;
        return;
      case Machine::rally_car:
        session.logic ().m_equip.rally_car.lights_on =
          !session.logic ().m_equip.rally_car.lights_on;
        return;
      case Machine::garbage_truck:
        session.logic ().m_equip.garbage_truck.lights_on =
          !session.logic ().m_equip.garbage_truck.lights_on;
        return;
      case Machine::timber_truck:
        session.logic ().m_equip.timber_truck.lights_on =
          !session.logic ().m_equip.timber_truck.lights_on;
        return;
      case Machine::plane:
        session.logic ().m_equip.plane.lights_on =
          !session.logic ().m_equip.plane.lights_on;
        return;
      case Machine::monster_truck:
        session.logic ().m_equip.monster_truck.lights_on =
          !session.logic ().m_equip.monster_truck.lights_on;
        return;
      case Machine::ice_cream_truck:
        session.logic ().m_equip.ice_cream_truck.lights_on =
          !session.logic ().m_equip.ice_cream_truck.lights_on;
        return;
      case Machine::police_car:
        session.logic ().m_equip.police_car.lights_on =
          !session.logic ().m_equip.police_car.lights_on;
        return;
      default:
        return;
      }
    case Verb::harvester_load: {
      HarvesterEquip& equip = session.logic ().m_equip.harvester;
      if (!equip.held_tree)
        return;
      const mov::Car& harvester = session.harvester ();
      if (equip.bunk_logs.size () < HarvesterEquip::max_bunk_logs) {
        equip.bunk_logs.push_back (*equip.held_tree);
        session.dust ().emit (
          harvester.point (displacement (Vec3 (0.0f, 1.85f, -1.48f))),
          velocity (Vec3 (0.0f, 1.8f, 0.0f)),
          6,
          DisplayColor (0.86f, 0.68f, 0.36f));
      } else {
        const CarPose hpose = poses (session.fleet ()).harvester;
        const position_t drop_pt = harvester_head_position (hpose, equip);
        affording::drop_harvester_log (
          equip, terrain, drop_pt, harvester.left (), *equip.held_tree);
      }
      equip.held_tree.reset ();
      equip.cutting = false;
      equip.cut_progress = 0.0f * proportion[one];
      return;
    }
    case Verb::harvester_drop: {
      HarvesterEquip& equip = session.logic ().m_equip.harvester;
      const mov::Car& harvester = session.harvester ();
      if (equip.held_tree) {
        const CarPose hpose = poses (session.fleet ()).harvester;
        const position_t drop_pt = harvester_head_position (hpose, equip);
        affording::drop_harvester_log (
          equip, terrain, drop_pt, harvester.left (), *equip.held_tree);
        equip.held_tree.reset ();
      } else if (!equip.bunk_logs.empty ()) {
        const position_t behind =
          harvester.point (displacement (Vec3 (1.8f, 0.0f, -1.6f)));
        affording::drop_harvester_log (equip,
                                       terrain,
                                       behind,
                                       harvester.forward (),
                                       equip.bunk_logs.back ());
        equip.bunk_logs.pop_back ();
      }
      return;
    }
    case Verb::haul:
      take_rope (session, a.machine);
      return;
    case Verb::ride_along:
      if (around)
        for (const CompanionSnapshot& peer : around->companions)
          if (peer.player == a.peer &&
              seat_available (peer, a.machine, around->companions)) {
            take_seat (session, peer, a.machine);
            break;
          }
      return;
    case Verb::take:
      get_in (session, a.machine);
      return;
    case Verb::step_out:
      if (around && a.machine == Machine::boat)
        if (auto step = repair::landing (session.boat (), *around))
          session.set_boat_landing (*step);
      step_out (session, a.machine);
      return;
    case Verb::wait_ferry:
    case Verb::board_ferry:
    case Verb::wait_train:
    case Verb::board_train: {
      const bool ferry =
        a.verb == Verb::wait_ferry || a.verb == Verb::board_ferry;
      const auto* line = ferry ? around->ferry : around->rail;
      if (!line)
        return;
      const auto current = affording::at_station (session, *around, *line);
      if (!current || !current->same_offer (a))
        return;
      if (a.verb == Verb::wait_ferry || a.verb == Verb::wait_train)
        wait_for_bus (session.logic (), *line, a.object);
      else
        board_bus (session, *line, a.object);
      return;
    }
    case Verb::leave_ferry:
    case Verb::leave_train:
    case Verb::leave_bus: {
      if (!around)
        return;
      const auto* line = a.verb == Verb::leave_ferry   ? around->ferry
                         : a.verb == Verb::leave_train ? around->rail
                                                       : around->bus;
      if (line &&
          affording::passenger_offer (session.logic (), *line).same_offer (a))
        leave_bus (session, *line);
      return;
    }
    case Verb::take_portion:
    case Verb::return_portion:
    case Verb::give_portion:
    case Verb::store_portion:
    case Verb::leave_portion:
    case Verb::wait_at_market:
    case Verb::start_supper:
    case Verb::wait_at_fire:
    case Verb::share_supper:
      if (around)
        market::take_portion (a, session, *around);
      return;
    case Verb::board_pickup:
    case Verb::await_driver:
    case Verb::ride_ahead:
    case Verb::leave_pickup:
      if (around)
        market::take_ride (a, session, *around);
      return;
    case Verb::board_bus: {
      if (!around || affording::by_bus_door (session, *around) != a.object)
        return;
      // Pick the lowest free seat among the front eight seats on this bus.
      std::array<bool, bus_passenger_seats> taken {};
      for (const CompanionSnapshot& peer : around->companions)
        if (peer.mode == Doing::on_the_bus () && peer.bus == a.object &&
            peer.bus_seat < taken.size ())
          taken[peer.bus_seat] = true;
      const auto seat = std::ranges::find (taken, false);
      if (seat != taken.end ())
        board_bus (session, *around->bus, a.object, seat - taken.begin ());
      return;
    }
    case Verb::stuck:
      return;
    }
  }

  void press_buttons (GameSession& session,
                      const map::SurfaceGeometry& terrain,
                      const Surroundings* around,
                      InputFrame& input) {
    using Verb = Affordance::Verb;
    const std::pair<Button, bool*> presses[] = {
      { Button::use, &input.use },
      { Button::mount, &input.toggle_mount },
      { Button::hammock, &input.hang_hammock },
      { Button::fire, &input.light_fire },
      { Button::pogo, &input.toggle_pogo },
    };
    bool any = false;
    for (const auto& [button, pressed] : presses)
      any = any || *pressed;
    if (!any)
      return;
    const Affordances here = affordances (session, terrain, around);
    for (const auto& [button, pressed] : presses) {
      if (!*pressed)
        continue;
      const auto a = here.for_button (button);
      if (!a)
        continue;
      *pressed = false;
      perform (session, terrain, around, *a);
      // Lying down or sitting to rest, the walker lets go of everything else.
      if (a->verb == Verb::lie_down || a->verb == Verb::sit_bench ||
          a->verb == Verb::rest_shelter ||
          (a->verb == Verb::visit_riga && session.logic ().m_camp.resting)) {
        input = {};
        return;
      }
    }
  }
}
