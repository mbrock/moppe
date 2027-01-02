// What the HUD is told each frame and draws: the prompts and readings of
// camp, fishing, and the basket, the waymarks, the chart, the map sheet,
// the trail map, and the quit question.

#include <moppe/game/affordances.hh>
#include <moppe/game/boatyard.hh>
#include <moppe/game/bus_render.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/companionship.hh>
#include <moppe/game/crane_truck.hh>
#include <moppe/game/customizer.hh>
#include <moppe/game/directions.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/generated_world.hh>
#include <moppe/game/heads_up.hh>
#include <moppe/game/irrigation_play.hh>
#include <moppe/game/keeper.hh>
#include <moppe/game/lunar_realm.hh>
#include <moppe/game/map_vectors_ink.hh>
#include <moppe/game/market.hh>
#include <moppe/game/market_call.hh>
#include <moppe/game/market_chart.hh>
#include <moppe/game/market_ride.hh>
#include <moppe/game/opening_director.hh>
#include <moppe/game/pointing.hh>
#include <moppe/game/rescue_cutscene.hh>
#include <moppe/game/sauna_model.hh>
#include <moppe/game/scan.hh>
#include <moppe/game/target_range_render.hh>
#include <moppe/game/trailhead_base.hh>
#include <moppe/game/wildfire.hh>
#include <moppe/game/world_places.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/mov/box3d_vec.hh>
#include <moppe/platform/platform.hh>
#include <moppe/platform/voice.hh>
#include <moppe/profile.hh>
#include <moppe/render/panels.hh>
#include <moppe/shared/figure.hh>
#include <moppe/shared/fishing.hh>

#include <numbers>

namespace moppe::game {
  std::string fry_label (const GameLogicState& logic) {
    return logic.m_fishing.creel.kept () > 0 ? "Fry the fish"
           : logic.m_basket.eggs > 0         ? "Fry the eggs"
                                             : "Fry the mushrooms";
  }

  namespace {
    // One leaf per pass through each timing gate. When the rider lifts,
    // let the three pairs scatter rather than putting up a results panel.
    void echo_leaves (render::CurveList& ink,
                      const DownhillClock& clock,
                      points_t centre) {
      const DisplayColor pine (.04f, .12f, .13f);
      const DisplayColor gold (1.f, .76f, .22f);
      const DisplayColor copper (1.f, .41f, .14f);
      const DisplayColor empty (.44f, .54f, .55f);
      constexpr auto fall = 2.4f * u::s;
      for (std::size_t i = 0; i < clock.paired.size (); ++i) {
        for (int side : { -1, 1 }) {
          const auto delay = (.26f * i + (side > 0 ? .16f : 0.f)) * u::s;
          const auto t = band (delay, delay + fall, clock.quiet_age)
                           .numerical_value_in (one);
          if (t >= 1.f)
            continue;
          const bool first = clock.laps || i < clock.passed;
          const auto colour = side < 0 ? (first ? gold : empty)
                                       : (clock.paired[i] ? copper : empty);
          const auto x = points_value (centre) + (float (i) - 1.f) * 44.f +
                         side * 5.f +
                         t * (32.f + side * 22.f * std::sin (t * 8.f + i));
          const auto y = 28.f + t * (72.f + 12.f * side);
          const auto dx = side * 11.f;
          const auto alpha = 1.f - t * t;
          ink.add_quadratic (x,
                             y,
                             x + dx * .3f,
                             y - 10.f,
                             x + dx,
                             y - 14.f,
                             5.f,
                             .45f,
                             colour,
                             alpha,
                             {},
                             0,
                             0,
                             0,
                             pine,
                             alpha,
                             1.6f);
          ink.add_quadratic (x,
                             y + 2.f,
                             x + dx * .3f,
                             y - 6.f,
                             x + dx * .77f,
                             y - 11.f,
                             .85f,
                             .2f,
                             pine,
                             alpha);
        }
      }
    }

    market::Reading trade_here (const HudWorld& w) {
      if (!w.places.market)
        return {};
      return market::chart (*w.places.market,
                            w.session.logic (),
                            w.session.subject_position (),
                            w.places.period);
    }

    const market::Neighbours* lane_here (const HudWorld& w) {
      return market::lane_by (
        w.places.market.get (), w.session.subject_position (), w.places.period);
    }

    void footways (const HudWorld& w,
                   MapPen& pen,
                   render::CurveList& curves,
                   const MapViewTransform& view) {
      const auto place = trade_here (w);
      const DisplayColor ticket { .57f, .205f, .056f };
      if (place.trail)
        pen.footway (curves,
                     view,
                     place.trail->walk.points,
                     place.after_supper ? ticket
                                        : DisplayColor (.77f, .165f, .064f));
      if (const auto* van = place.service) {
        if (place.aboard || (view.span_x > 750.f * u::m && !place.trail))
          pen.footway (curves, view, van->itinerary, ticket, 42000.f * u::m);
        if (!place.aboard && (!place.trail || place.after_supper)) {
          const auto& stop = place.back ? van->unload : van->load;
          pen.footway (curves, view, stop.passenger.points, ticket);
        }
      }
      if (place.hall && !place.trail && !place.aboard &&
          view.span_x < 750.f * u::m)
        for (const auto& e : w.places.market->errands)
          if (e.hall == *place.hall) {
            const bool catch_of_day = e.goods == market::Goods::herring;
            pen.footway (curves,
                         view,
                         e.walk.points,
                         catch_of_day ? DisplayColor (.04f, .27f, .51f)
                                      : DisplayColor (.065f, .33f, .17f));
          }
      if (view.span_x > 975.f * u::m)
        return;
      if (const auto* pair = lane_here (w)) {
        if (pair->roof)
          pen.footway (curves,
                       view,
                       pair->roof->through.points,
                       { .29f, .23f, .15f },
                       245.f * u::m);
        pen.footway (curves, view, pair->walk.points, { .055f, .31f, .17f });
        const auto& ink = w.session.logic ().m_hospitality.footsteps;
        if (!ink.points.empty ())
          pen.footway (curves, view, ink.points, { .68f, .083f, .109f });
      }
    }

    bool sharing_ride_with (const GameLogicState& logic,
                            std::uint64_t my_id,
                            const RemotePeer& peer,
                            const CompanionSnapshot& theirs) {
      // A passenger waiting in a parked machine still needs to see
      // its owner walking over, and the owner needs to see them.
      if (const auto seat = passenger_in (logic.m_doing))
        return logic.m_ride_peer == peer.player &&
               driven_machine (theirs.mode) == seat;
      if (const auto seat = passenger_in (theirs.mode))
        return theirs.ride_target == my_id &&
               driven_machine (logic.m_doing) == seat;
      return false;
    }

    // A name at the head of a sentence.
    std::string first_up (std::string_view name) {
      std::string word (name);
      if (!word.empty () && word[0] >= 'a' && word[0] <= 'z')
        word[0] = static_cast<char> (word[0] - 'a' + 'A');
      return word;
    }

    // How the HUD words an affordance: with a key for it, and without.
    std::pair<std::string, std::string> worded (const Affordance& a,
                                                const HudWorld& w) {
      using Verb = Affordance::Verb;
      using Words = std::pair<std::string, std::string>;
      const GameLogicState& logic = w.session.logic ();
      const bool touch = platform::touch_controls ();
      const auto same = [] (std::string words) {
        return Words { words, words };
      };
      const std::string name = machine_kind (a.machine).name;
      switch (a.verb) {
      case Verb::let_go_rope:
        return same ("Let go of " + name);
      case Verb::tend_line:
        switch (a.moment) {
        case Affordance::Moment::wind:
          return { "Reel in", "Waiting" };
        case Affordance::Moment::strike:
          return { "Strike!", "A bite!" };
        default:
          return same ("Reeling");
        }
      case Verb::pick: {
        const std::string kind =
          mushroom_name (w.mushrooms.site (a.object).kind);
        if (a.refused)
          return same (first_up (kind) + " -- poisonous, leave it be");
        return { "Pick", first_up (kind) };
      }
      case Verb::take_egg:
        if (a.refused)
          return same ("The basket holds no more eggs");
        return { "Take", "Egg" };
      case Verb::cook: {
        // A fish goes in first, then eggs, then mushrooms.
        const Camp& camp = logic.m_camp;
        const bool fish =
          camp.pan.on ? camp.pan.has_fish : logic.m_fishing.creel.kept () > 0;
        const bool eggs =
          camp.pan.on ? camp.pan.eggs > 0 : logic.m_basket.eggs > 0;
        using M = Affordance::Moment;
        switch (a.moment) {
        case M::ordinary:
          return { "Cook", fry_label (logic) };
        case M::turn:
          return same (fish ? "Flip" : eggs ? "Shake" : "Toss");
        case M::busy:
          return same ("Frying");
        case M::eat:
          return { "Eat", "Ready" };
        case M::burnt:
          return { "Eat anyway", "Burnt" };
        default:
          break;
        }
        return same ("");
      }
      case Verb::get_up:
        if (logic.m_camp.place_rest.kind == PlaceRest::Kind::bench)
          return same (touch ? "Stand up" : "Stand up  (W: pass time)");
        return same ("Get up");
      case Verb::steam_stones:
        return same ("Steam the stones");
      case Verb::visit_riga:
        if (touch && a.activity == RigaAction::sand && !a.object)
          return same ("Tap the sand or the digger");
        if (a.activity == RigaAction::sand && !a.object)
          return { "Click sand to scoop   ·   F to ride the digger",
                   "Click the sand or the digger" };
        return same (riga::label (logic.m_riga, a, logic.m_total_time));
      case Verb::lie_down:
        return { "Lie down", "The hammock" };
      case Verb::lift_plank:
        return { "Pick up the plank", "A plank for the missing tread" };
      case Verb::lower_plank:
        return { "Put the plank down", "Carry it to the end of the pier" };
      case Verb::load_plank:
        return { "Stow the plank", "Lay it along the gunwale" };
      case Verb::unload_plank:
        return { "Take the plank ashore", "The plank in the skiff" };
      case Verb::return_plank:
        return { "Put the plank back", "The workbench" };
      case Verb::mend_pier:
        return { "Fit the last plank", "The end of the pier" };
      case Verb::sit_bench:
        return { "Sit", "Bench" };
      case Verb::rest_shelter:
        if (a.object)
          return { "Sleep in bed", "Cottage bed" };
        return { "Rest in the shelter", "Timber shelter (vindskydd)" };
      case Verb::read_kiosk:
        return { "Inspect the route map", "Trailhead route map" };
      case Verb::use_computer:
        return { "Use computer", "Programming workstation" };
      case Verb::use_radar:
        return { "Use radar console", "Mission control radar" };
      case Verb::hang_hammock:
        return { "Hang", "Hammock" };
      case Verb::take_down_hammock:
        return same ("Take down the hammock");
      case Verb::tend_beacon:
        return { "Light the beacon", "The beacon's fire is laid" };
      case Verb::light_fire:
        return same ("Light a fire");
      case Verb::douse_fire:
        return same ("Put out the fire");
      case Verb::cast:
        return same ("Cast");
      case Verb::take_water:
        return { "Fill", "Water" };
      case Verb::filter_water:
        if (a.moment == Affordance::Moment::busy)
          return same ("Filtering");
        return { "Filter", "Raw water" };
      case Verb::drink_water:
        return { "Drink", "Clean water" };
      case Verb::mount_pogo:
        return { "Bounce on pogo stick", "Pogo stick" };
      case Verb::dismount_pogo:
        return same ("Put away pogo stick");
      case Verb::deploy_parachute:
        return { "Open parachute", "Parachute ready" };
      case Verb::cut_parachute:
        return same ("Cut parachute");
      case Verb::take_hose:
        return { touch ? "Take fire hose" : "Take fire hose  (F: drive)",
                 "Fire hose" };
      case Verb::drop_hose:
        return same ("Put away fire hose");
      case Verb::load_jeep_in_pickup:
        if (!touch && w.session.logic ().m_doing == Doing::on_foot ())
          return { "Load jeep into pickup  (F: drive)", "Jeep ready to load" };
        return { "Load jeep into pickup", "Jeep ready to load" };
      case Verb::unload_jeep_from_pickup:
        if (!touch && w.session.logic ().m_doing == Doing::on_foot ())
          return { "Unload jeep  (F: drive)", "Jeep in pickup bed" };
        return { "Unload jeep", "Jeep in pickup bed" };
      case Verb::drop_bike:
        return same ("Release the motocross bike");
      case Verb::deploy_glider:
        return { "Deploy glider", "Glider ready" };
      case Verb::let_load_go:
        return { "Let " + name + " go", first_up (name) + " is on the line" };
      case Verb::hook:
        if (a.refused)
          return same (first_up (name) + " is too heavy for the crane");
        return { "Hook " + name, first_up (name) + " is under the hook" };
      case Verb::deploy_bucket:
        return { "Lower water bucket", "Water bucket" };
      case Verb::stow_bucket:
        return same ("Stow water bucket");
      case Verb::drop_water:
        return { "Drop water", "Water bucket ready" };
      case Verb::water_cannon:
        return { "Water cannon", "Water cannon" };
      case Verb::toggle_lights: {
        const FleetEquip& equip = w.session.logic ().m_equip;
        bool on = false;
        switch (a.machine) {
        case Machine::fire_truck:
          on =
            w.fire_truck ? w.fire_truck->lights_on : equip.fire_truck.lights_on;
          break;
        case Machine::harvester:
          on = w.harvester ? w.harvester->lights_on : equip.harvester.lights_on;
          break;
        case Machine::rally_car:
          on = w.rally_car ? w.rally_car->lights_on : equip.rally_car.lights_on;
          break;
        case Machine::garbage_truck:
          on = equip.garbage_truck.lights_on;
          break;
        case Machine::school_bus:
          on = equip.school_bus_lights;
          break;
        case Machine::crane_truck:
          on = equip.crane_truck.lights_on;
          break;
        case Machine::timber_truck:
          on = equip.timber_truck.lights_on;
          break;
        case Machine::plane:
          on = equip.plane.lights_on;
          break;
        case Machine::monster_truck:
          on = equip.monster_truck.lights_on;
          break;
        case Machine::ice_cream_truck:
          on = equip.ice_cream_truck.lights_on;
          break;
        case Machine::police_car:
          on = equip.police_car.lights_on;
          break;
        default:
          break;
        }
        return same (on ? "Lights off" : "Lights on");
      }
      case Verb::harvester_cut:
        return w.harvester && w.harvester->fallen_in_reach
                 ? Words { "Grab fallen tree", "Grab fallen tree" }
                 : Words { "Cut tree", "Cut tree" };
      case Verb::harvester_load: {
        const std::size_t logs =
          w.harvester ? w.harvester->bunk_logs.size () : 0u;
        return same (logs < HarvesterEquip::max_bunk_logs ? "Load rack"
                                                          : "Drop tree");
      }
      case Verb::harvester_drop:
        return same (w.harvester && w.harvester->held_tree ? "Drop tree"
                                                           : "Unload rack");
      case Verb::rally_turbo:
        return { "Turbo", "Turbo" };
      case Verb::garbage_compact:
        return { "Run compactor", "Compactor" };
      case Verb::timber_crane:
        return { "Timber crane", "Timber crane" };
      case Verb::crane_set_up:
        return { "Set up the crane", "Crane" };
      case Verb::crane_lower:
        return same ("Lower hook");
      case Verb::crane_pack_up:
        return same (w.session.logic ().m_equip.crane_truck.rigged
                       ? "Reset crane"
                       : "Finish packing now");
      case Verb::plane_smoke:
        return { "Skywriting smoke", "Sky smoke" };
      case Verb::monster_nitro:
        return { "Nitro flames", "Nitro" };
      case Verb::ice_cream_party:
        return { "Ice cream party", "Party" };
      case Verb::shuttle_burn:
        return { "Main engines", "RS-25 burn" };
      case Verb::shuttle_bay:
        return same (w.session.logic ().m_equip.nasa_shuttle.bay_doors_open
                       ? "Close payload bay"
                       : "Open payload bay");
      case Verb::shuttle_chute:
        return same (w.session.logic ().m_equip.nasa_shuttle.chute_deployed
                       ? "Cut parachute"
                       : "Landing parachute");
      case Verb::police_beacons:
        return same (w.session.logic ().m_equip.police_car.beacons
                       ? "Blue lights off"
                       : "Blue lights on");
      case Verb::haul:
        // The boat and the jet ski are dragged the other way, back into
        // the water.
        if (a.machine == Machine::boat)
          return { "Drag the boat by its handle", "The boat is aground" };
        if (a.machine == Machine::jet_ski)
          return { "Drag the jet ski by its bow", "The jet ski is aground" };
        return { "Haul " + name + " out", first_up (name) + " is stuck" };
      case Verb::ride_along:
        return { "Ride along in " + name, "A seat is free in " + name };
      case Verb::take:
        if (a.refused)
          return same ("Locked • Earn " +
                       std::to_string (unlock_badges (a.machine)) +
                       " trail badges");
        return { machine_kind (a.machine).take,
                 machine_kind (a.machine).at_hand };
      case Verb::step_out:
        if (machine_kind (a.machine).medium == Medium::air &&
            !w.session.can_step_out_of_aircraft ())
          return same ("Jump out");
        return same (machine_kind (a.machine).leave);
      case Verb::wait_at_market: {
        const auto& logic = w.session.logic ();
        const auto call = w.places.market
                            ? market::next_call (*w.places.market,
                                                 logic.m_camp.place_rest.seat,
                                                 w.places.period,
                                                 bus_time (logic))
                            : std::nullopt;
        if (!call)
          return same ("Watch the market");
        const auto& day = w.places.market;
        using Kind = market::Call::Kind;
        const auto work = [&] {
          switch (call->kind) {
          case Kind::garden:
            return "the gardener";
          case Kind::quay:
            return "the catch";
          case Kind::departure:
            return "the last call to board";
          case Kind::loading:
            return "the driver";
          case Kind::van:
            return "the pickup";
          case Kind::supper:
            return "the supper parcel";
          case Kind::both:
            return "both orders";
          case Kind::homeward:
            return "the ride home";
          case Kind::neighbours:
            return "the neighbours";
          }
          return "the market";
        };
        if (call->kind == Kind::homeward || call->kind == Kind::departure)
          for (const auto& job : day->hauls) {
            const bool back = call->kind == Kind::homeward;
            const auto& stop = back ? job.unload : job.load;
            if (call->hall == stop.hall) {
              const auto& to =
                day->halls[back ? job.load.hall : job.unload.hall];
              return { std::string (call->next_round ? "Next ride to "
                                                     : "Wait to board for ") +
                         to.name + (touch ? "" : " · F to rise"),
                       "Pickup in " +
                         std::to_string (int (std::ceil (
                           seconds_value (call->wait + market::Call::boarding) /
                           60.f))) +
                         " min" };
            }
          }
        return { std::string (call->next_round ? "Next round, wait for "
                                               : "Wait for ") +
                   work () + (touch ? "" : " · F to rise"),
                 "Watch the road" };
      }
      case Verb::take_portion:
      case Verb::return_portion:
      case Verb::give_portion:
      case Verb::store_portion:
      case Verb::leave_portion:
      case Verb::start_supper:
      case Verb::wait_at_fire:
      case Verb::share_supper: {
        const auto* day =
          w.around.places ? w.around.places->market.get () : nullptr;
        if (!day || a.object >= day->suppers.size ())
          return same ("Supper");
        const auto& trip = day->suppers[a.object];
        const auto& food = day->traffic.deliveries[trip.delivery];
        const std::string where (day->name (food.destination));
        if (a.verb == Verb::take_portion) {
          const bool fish = food.goods == market::Goods::herring;
          const bool early =
            trip.second &&
            market::phase (bus_time (w.session.logic ())) < trip.second_ready;
          const auto what = early         ? (fish ? "herring" : "greens")
                            : trip.second ? "both orders"
                                          : "supper";
          return { "Take " + std::string (what) + " to " + where,
                   (fish ? "Herring from " : "Greens from ") +
                     std::string (day->name (food.origin)) };
        }
        if (a.verb == Verb::return_portion)
          return same ("Put the parcel back");
        if (a.verb == Verb::give_portion)
          return same ("Give supper to the keeper of " + where);
        if (a.verb == Verb::store_portion)
          return { "Leave supper in the cupboard", "For " + where };
        if (a.verb == Verb::leave_portion)
          return same ("Leave supper by the fire");
        const auto now = market::phase (bus_time (logic));
        const auto* pickup = market::last_pickup (*day, trip.hall);
        const auto remaining =
          pickup ? pickup->homeward->depart - now : seconds_t {};
        const auto ride = [&] () -> std::string {
          if (!pickup)
            return {};
          if (remaining <= seconds_t {})
            return " · pickup gone";
          if (remaining < 60.f * u::s)
            return " · pickup in under 1 min";
          return " · pickup in " +
                 std::to_string (int (seconds_value (remaining) / 60.f)) +
                 " min";
        };
        if (a.verb == Verb::start_supper) {
          const std::string cook = food.goods == market::Goods::herring
                                     ? "Cook herring now"
                                     : "Cook greens now";
          return same (cook + ride ());
        }
        if (a.verb == Verb::wait_at_fire) {
          if (trip.second && now < trip.leave_fire) {
            const auto time = std::to_string (
              int (std::ceil (seconds_value (trip.home - now) / 60.f)));
            return same (
              "Wait " + time + " min for " +
              (food.goods == market::Goods::herring ? "greens" : "herring"));
          }
          return { "Wait for the keeper", touch ? "Get up" : "Get up with F" };
        }
        const auto* gift =
          w.session.logic ().m_hospitality.last (trip.delivery);
        const bool mixed = gift && market::both_orders (trip, *gift);
        const std::string share = mixed ? "Share herring and greens"
                                  : food.goods == market::Goods::herring
                                    ? "Share the herring"
                                    : "Share the greens";
        return { share + ride (), "There's a bowl for you" };
      }
      case Verb::board_pickup:
      case Verb::await_driver:
      case Verb::ride_ahead:
      case Verb::leave_pickup: {
        const auto* day =
          w.around.places ? w.around.places->market.get () : nullptr;
        if (!day || a.object >= day->hauls.size ())
          return same ("Market pickup");
        const auto& job = day->hauls[a.object];
        const auto now = market::phase (bus_time (w.session.logic ()));
        const auto run = job.leg (day->traffic.runs[job.run], now);
        const auto& next = day->halls[run.to.hall].name;
        const auto& from = day->halls[run.from.hall].name;
        if (a.verb == Verb::board_pickup)
          return { "Ride to " + next, "A seat in the market pickup" };
        if (a.verb == Verb::await_driver)
          return same ("Wait for departure to " + next);
        if (a.verb == Verb::ride_ahead)
          return same ("Skip ahead to " + next);
        if (a.moment == Affordance::Moment::step_down)
          return same ("Get out at " + next);
        if (a.moment == Affordance::Moment::ordinary)
          return same ("Get out at " + from);
        if (a.moment == Affordance::Moment::stay_on)
          return same ("Stay in the cab");
        return same ("Get out on arrival at " + next);
      }
      case Verb::board_bus:
        return { "Board the bus", "The bus" };
      case Verb::wait_train:
        return same ("Wait for the train");
      case Verb::board_train:
        return { "Board the train", "The train" };
      case Verb::wait_ferry:
        return same ("Wait for the ferry");
      case Verb::board_ferry:
        return { "Board the ferry", "The ferry" };
      case Verb::leave_ferry:
      case Verb::leave_train:
      case Verb::leave_bus: {
        const auto& line = a.verb == Verb::leave_ferry   ? *w.around.ferry
                           : a.verb == Verb::leave_train ? *w.around.rail
                                                         : w.bus;
        const auto stops = line.stops ();
        if (a.object >= stops.size ())
          return same ("Get off");
        const auto& next = stops[a.object].name;
        if (a.moment == Affordance::Moment::step_down)
          return same ("Get off at " + next);
        if (a.moment == Affordance::Moment::stay_on)
          return { "Stay on", "Getting off at " + next };
        return { "Get off at " + next, "Next stop: " + next };
      }
      case Verb::stuck:
        if (touch)
          return same ("Stuck! Step out and haul");
        return { "Stuck! Press G to rescue, or step out and haul",
                 "Stuck! Keep at it, or step out and haul" };
      }
      return same ("");
    }
  }

  void HeadsUp::add_prompt (HudState& state, const HudWorld& w) {
    using Verb = Affordance::Verb;
    const bool on_moon = w.session.logic ().m_on_moon;
    const auto& car = w.session.logic ().m_cable;
    if (!on_moon && car.line.outing && car.cue ()) {
      state.cable = &car;
      state.notice = car.cue ();
      state.notice_age = 1.f * u::s;
    }
    if (!on_moon && (car.label () || car.mounted ())) {
      state.using_gamepad = using_gamepad;
      state.can_mount_pogo = false;
      if (car.label ()) {
        state.cable = &car;
        state.prompt_keyed = state.prompt_unkeyed = car.label ();
        state.prompt_key = Button::use;
      }
      return;
    }
    const auto& room = w.session.logic ().m_sauna;
    if (w.sauna && !on_moon &&
        w.session.logic ().m_doing == Doing::on_foot () &&
        room.view > .01f * proportion[one]) {
      const auto p =
        w.sauna->local (w.session.walker ().position (), w.ground.period ());
      const auto use = room.use (p, w.sauna->landing, using_gamepad);
      if (use.label || room.under_roof || room.busy () ||
          room.intent != SaunaIntent::none) {
        state.using_gamepad = using_gamepad;
        state.can_mount_pogo = false;
        if (use.label) {
          state.prompt_keyed = state.prompt_unkeyed = use.label;
          state.prompt_key = Button::use;
          state.sauna_use = true;
        }
        if (room.area == SaunaArea::hot && use.label && !room.seated) {
          const auto& heat = room.heat;
          if (heat.can (SaunaAction::light) || heat.can (SaunaAction::feed))
            state.button_offers[state.button_offer_count++] = {
              Button::fire,
              heat.can (SaunaAction::light) ? "Light the stove" : "Add a log"
            };
          state.button_offers[state.button_offer_count++] = {
            Button::hammock,
            heat.draft_open ? "Dampen the fire" : "Open the vent"
          };
        }
        return;
      }
    }
    const Affordances here =
      affordances (w.session, *w.around.surface, on_moon ? nullptr : &w.around);
    auto prompt = here.prompt ();
    // Keep the bottle in place while it filters, without displacing
    // another activity or publishing a button for a passive step.
    const auto& bottle = w.session.logic ().m_canteen;
    if (bottle.state == Canteen::State::filtering && state.on_foot &&
        (!prompt || prompt->verb == Verb::cast)) {
      prompt = Affordance { .verb = Verb::filter_water,
                            .moment = Affordance::Moment::busy };
      state.filtering = bottle.filter_progress;
    }
    if (prompt) {
      const auto& a = *prompt;
      std::tie (m_prompts.keyed, m_prompts.unkeyed) = worded (a, w);
      if (w.session.logic ().m_doing == Doing::driving (Machine::crane_truck) &&
          (a.verb == Verb::hook || a.verb == Verb::let_load_go) &&
          w.session.logic ().m_equip.crane_truck.rigged)
        m_prompts.keyed += "  ·  R: reset";
      // What will not do, and what goes on by itself, shows no key.
      const bool keyless = a.refused || a.moment == Affordance::Moment::busy;
      state.prompt_key = keyless ? std::nullopt : a.button;
      if (state.prompt_key || a.moment == Affordance::Moment::busy)
        state.prompt_act = a;
      if (a.verb == Verb::take_water || a.verb == Verb::filter_water ||
          a.verb == Verb::drink_water) {
        const auto use = here.for_button (Button::use);
        if (use && use->verb == Verb::cast && !use->refused)
          state.shore_cast = use;
      }
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    }
    const auto& trip = w.session.logic ();
    const auto tow = driven_machine (trip.m_doing);
    const auto& rack = trip.m_equip.water_cargo;
    if (trip.m_total_time < trip.m_trailer_until) {
      m_prompts.keyed = trip.m_trailer_notice;
      m_prompts.unkeyed = m_prompts.keyed;
      state.prompt_key = std::nullopt;
      state.prompt_act.reset ();
      state.shore_cast.reset ();
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!platform::touch_controls () && tow == Machine::pickup &&
               w.session.unlocked (Machine::jet_ski) &&
               w.session.machine_body (*tow).velocity.magnitude () <
                 .8f * u::m / u::s) {
      std::string hint = rack.boat ? "U Launch boat  ·  " : "U Load boat  ·  ";
      hint += rack.ski ? "Z Launch jet ski" : "Z Load jet ski";
      if (state.prompt_keyed)
        m_prompts.keyed += "  ·  " + hint;
      else
        m_prompts.keyed = hint;
      state.prompt_keyed = m_prompts.keyed.c_str ();
    }
    if (!state.prompt_keyed &&
        w.session.logic ().m_doing == Doing::driving (Machine::fire_truck)) {
      if (w.fire_notice_age < 5.0f * u::s) {
        m_prompts.keyed = "Forest fire extinguished!";
        m_prompts.unkeyed = m_prompts.keyed;
        state.prompt_key = std::nullopt;
      } else if (w.fire_truck && w.fire_truck->spraying) {
        m_prompts.keyed = w.session.orbit || platform::touch_controls ()
                            ? "Spraying water cannon (drag to aim)"
                            : "Spraying water cannon (aim with mouse)";
        m_prompts.unkeyed = m_prompts.keyed;
        state.prompt_key = std::nullopt;
      } else {
        m_prompts.keyed = w.session.orbit
                            ? "Hold for water cannon  (drag to aim, R: lights)"
                            : "Hold for water cannon  (R: lights)";
        m_prompts.unkeyed = "Water cannon";
        state.prompt_key = Button::use;
      }
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed && w.session.logic ().m_doing ==
                                        Doing::driving (Machine::harvester)) {
      const HarvesterEquip* he = w.harvester;
      const std::size_t logs = he ? he->bunk_logs.size () : 0u;
      const std::string rack = std::to_string (logs) + "/" +
                               std::to_string (HarvesterEquip::max_bunk_logs);
      if (he && he->cutting && he->cut_progress > 0.01f * proportion[one]) {
        const int pct = static_cast<int> (
          std::lround (he->cut_progress.numerical_value_in (one) * 100.0f));
        m_prompts.keyed = "Sawing tree... " + std::to_string (pct) + "%";
        m_prompts.unkeyed = m_prompts.keyed;
        state.prompt_key = std::nullopt;
      } else if (he && he->held_tree) {
        if (logs < HarvesterEquip::max_bunk_logs) {
          m_prompts.keyed =
            "Load tree onto rack (" + rack + ")  (T: drop, R: lights)";
          m_prompts.unkeyed = "Load onto rack";
        } else {
          m_prompts.keyed = "Drop tree (rack full " + rack + ")  (R: lights)";
          m_prompts.unkeyed = "Drop tree";
        }
        state.prompt_key = Button::use;
      } else if (he && he->tree_in_reach) {
        m_prompts.keyed =
          logs > 0
            ? "Hold to grab & cut tree  (T: unload " + rack + ", R: lights)"
            : "Hold to grab & cut tree  (R: work lights)";
        m_prompts.unkeyed = "Grab & cut tree";
        state.prompt_key = Button::use;
      } else if (logs > 0) {
        m_prompts.keyed =
          "Drive near a tree to cut  (T: unload " + rack + ", R: lights)";
        m_prompts.unkeyed = "Harvester crane";
        state.prompt_key = Button::use;
      } else {
        m_prompts.keyed = "Drive near a tree & hold to cut  (R: work lights)";
        m_prompts.unkeyed = "Harvester crane";
        state.prompt_key = Button::use;
      }
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed && w.session.logic ().m_doing ==
                                        Doing::driving (Machine::rally_car)) {
      if (w.rally_car && w.rally_car->turbo) {
        m_prompts.keyed = "Turbo boost!  (R: rally lights)";
        m_prompts.unkeyed = "Turbo boost!";
        state.prompt_key = std::nullopt;
      } else {
        m_prompts.keyed = "Hold for turbo boost  (R: rally lights)";
        m_prompts.unkeyed = "Turbo boost";
        state.prompt_key = Button::use;
      }
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed &&
               w.session.logic ().m_doing ==
                 Doing::driving (Machine::garbage_truck)) {
      m_prompts.keyed = "Hold to run compactor  (R: beacons)";
      m_prompts.unkeyed = "Compactor";
      state.prompt_key = Button::use;
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed &&
               w.session.logic ().m_doing ==
                 Doing::driving (Machine::timber_truck)) {
      const auto logs = w.session.logic ().m_equip.timber_truck.log_count;
      const bool full = logs == TimberTruckEquip::max_logs;
      m_prompts.keyed =
        full ? "Truck full" : "Hold to load near forest machine";
      m_prompts.keyed += "  " + std::to_string (logs) + "/" +
                         std::to_string (TimberTruckEquip::max_logs);
      m_prompts.unkeyed = full ? "Truck full" : "Load logs";
      state.prompt_key = full ? std::nullopt : std::optional (Button::use);
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed && w.session.logic ().m_doing ==
                                        Doing::driving (Machine::crane_truck)) {
      const CraneTruckEquip& crane = w.session.logic ().m_equip.crane_truck;
      state.prompt_key = std::nullopt;
      if (operating_crane (w.session)) {
        m_prompts.keyed = "A/D: turn  ·  W/S: hook out/in  ·  Space/E: hook "
                          "up/down  ·  ";
        m_prompts.keyed += crane.load ? "F: let go  ·  R: reset" : "R: reset";
        m_prompts.unkeyed =
          crane.load ? "Set it down to let go" : "Bring the hook to a vehicle";
      } else if (crane.working ()) {
        m_prompts.unkeyed = crane.rigged ? "Setting up the crane..."
                            : crane.load ? "Lowering the load..."
                                         : "Packing up the crane...";
        m_prompts.keyed = m_prompts.unkeyed;
        if (crane.rigged)
          m_prompts.keyed += "  ·  R: reset";
        else if (!crane.load)
          m_prompts.keyed += "  ·  R: finish now";
      } else if (can_set_up_crane (w.session)) {
        m_prompts.keyed = "Set up the crane  (R: lights)";
        m_prompts.unkeyed = "Set up the crane";
        state.prompt_key = Button::use;
      } else {
        m_prompts.keyed = "Stop on level ground to set up the crane";
        m_prompts.unkeyed = m_prompts.keyed;
      }
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed &&
               w.session.logic ().m_doing == Doing::driving (Machine::plane)) {
      m_prompts.keyed =
        "Hold for sky smoke  (Space: climb, Shift: descend, R: lights)";
      m_prompts.unkeyed = "Sky smoke";
      state.prompt_key = Button::use;
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed && w.session.logic ().m_doing ==
                                        Doing::driving (Machine::police_car)) {
      const bool on = w.session.logic ().m_equip.police_car.beacons;
      m_prompts.keyed = on ? "Blue lights off  (R: headlights)"
                           : "Blue lights  (R: headlights)";
      m_prompts.unkeyed = on ? "Blue lights off" : "Blue lights";
      state.prompt_key = Button::use;
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed &&
               w.session.logic ().m_doing ==
                 Doing::driving (Machine::monster_truck)) {
      m_prompts.keyed = "Hold for nitro flames  (R: floodlights)";
      m_prompts.unkeyed = "Nitro flames";
      state.prompt_key = Button::use;
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed &&
               w.session.logic ().m_doing ==
                 Doing::driving (Machine::ice_cream_truck)) {
      m_prompts.keyed = "Hold for confetti party  (R: fairy lights)";
      m_prompts.unkeyed = "Party confetti";
      state.prompt_key = Button::use;
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed &&
               w.session.logic ().m_doing ==
                 Doing::driving (Machine::nasa_shuttle)) {
      const GameLogicState& logic = w.session.logic ();
      const bool bay_open = logic.m_equip.nasa_shuttle.bay_doors_open;
      const meters_t pos_y = y_of (w.session.nasa_shuttle ().position ());
      if (logic.m_on_moon) {
        const meters_t agl = pos_y - LunarRealm::base_elevation;
        if (logic.m_moon_transfer_age < 6.0f * u::s) {
          m_prompts.keyed =
            "MARE TRANQUILLITATIS  ·  Land & press F to moonwalk, or climb to "
            "return to Earth";
          m_prompts.unkeyed = "Mare Tranquillitatis";
          state.prompt_key = std::nullopt;
        } else if (agl >= LunarRealm::moon_tei_prompt_altitude) {
          m_prompts.keyed =
            "Trans-Earth Injection ready!  (B: return to Earth, or climb past "
            "1.5 km)";
          m_prompts.unkeyed = "Return to Earth";
          state.prompt_key = Button::pogo;
        } else {
          m_prompts.keyed =
            bay_open
              ? "Mare Tranquillitatis (1/6g)  ·  E: RS-25, F: moonwalk, R: "
                "close bay"
              : "Mare Tranquillitatis (1/6g)  ·  E: RS-25, F: moonwalk, R: "
                "payload bay";
          m_prompts.unkeyed = "RS-25 main engines";
          state.prompt_key = Button::use;
        }
      } else if (logic.m_moon_transfer_age < 6.0f * u::s &&
                 !logic.m_moon_transfer_to_moon) {
        m_prompts.keyed =
          "TRANS-EARTH INJECTION COMPLETE  ·  Welcome back to Earth!";
        m_prompts.unkeyed = "Re-entering Earth";
        state.prompt_key = std::nullopt;
      } else if (logic.m_equip.nasa_shuttle.chute_deployed) {
        const bool on_ground =
          w.session.nasa_shuttle ().grounded () ||
          w.session.nasa_shuttle ().altitude () <= 2.4f * u::m;
        m_prompts.keyed =
          on_ground
            ? "Runway drag chute deployed!  (T: jettison chute, E: takeoff)"
            : "NASA Landing Parachute deployed!  (A/D: steer, T: cut chute, E: "
              "go-around)";
        m_prompts.unkeyed = "Cut parachute";
        state.prompt_key = Button::fire;
      } else if (pos_y >= LunarRealm::earth_tli_prompt_altitude) {
        m_prompts.keyed =
          "Trans-Lunar Injection ready!  (B: go to the Moon, T: landing chute, "
          "or climb past 2.6 km)";
        m_prompts.unkeyed = "Go to the Moon";
        state.prompt_key = Button::pogo;
      } else {
        m_prompts.keyed =
          bay_open
            ? "Hold for RS-25 burn  (Space: climb for Moon, T: landing chute, "
              "R: close bay)"
            : "Hold for RS-25 burn  (Space: climb for Moon, T: landing chute, "
              "R: payload bay)";
        m_prompts.unkeyed = "RS-25 main engines";
        state.prompt_key = Button::use;
      }
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed && w.session.logic ().m_on_moon &&
               w.session.logic ().m_doing == Doing::on_foot ()) {
      const bool touch = platform::touch_controls ();
      m_prompts.keyed = touch ? "Mare Tranquillitatis (1/6g)"
                              : "Mare Tranquillitatis (1/6g)  ·  Space: lunar "
                                "jump, F: board NASA Shuttle";
      const auto& p = w.session.logic ().m_patrol;
      if (p.awake) {
        m_prompts.keyed =
          p.retry > seconds_t {} ? "Shields down! Recharging..."
          : p.remaining == 0
            ? (touch ? "Moon defended!"
                     : "Moon defended!  ·  F to board the shuttle")
            : std::string (touch ? "Aliens "
                                 : "R / left click  ·  Pulse   |   Aliens ") +
                std::to_string (p.remaining) + "   |   Shields " +
                std::to_string (p.shields);
      }
      m_prompts.unkeyed = m_prompts.keyed;
      state.prompt_key = std::nullopt;
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed && w.session.holding_fire_hose ()) {
      const bool on_pogo = w.session.logic ().m_doing == Doing::pogoing ();
      if (w.fire_notice_age < 5.0f * u::s) {
        m_prompts.keyed = "Forest fire extinguished!";
        m_prompts.unkeyed = m_prompts.keyed;
        state.prompt_key = std::nullopt;
      } else if (w.session.logic ().m_fire_hose_spraying) {
        m_prompts.keyed = on_pogo
                            ? "Spraying fire hose on pogo!  (R: drop hose)"
                            : "Spraying fire hose  (R: drop, B: pogo)";
        m_prompts.unkeyed = "Spraying fire hose";
        state.prompt_key = std::nullopt;
      } else {
        m_prompts.keyed = on_pogo ? "Hold for fire hose  (R: drop hose)"
                                  : "Hold for fire hose  (R: drop, B: pogo)";
        m_prompts.unkeyed = "Fire hose";
        state.prompt_key = Button::use;
      }
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    } else if (!state.prompt_keyed &&
               w.session.logic ().m_doing ==
                 Doing::driving (Machine::helicopter) &&
               !w.session.logic ().m_sling.hooked) {
      const GameLogicState& logic = w.session.logic ();
      const int pct_raw = static_cast<int> (std::lround (
        logic.m_heli_bucket_fill.numerical_value_in (one) * 100.0f));
      const int pct = std::min (100, ((pct_raw + 2) / 5) * 5);
      if (w.fire_notice_age < 5.0f * u::s) {
        m_prompts.keyed = "Forest fire extinguished!";
        m_prompts.unkeyed = m_prompts.keyed;
        state.prompt_key = std::nullopt;
      } else if (!logic.m_heli_bucket) {
        m_prompts.keyed = "Lower water bucket";
        m_prompts.unkeyed = "Water bucket";
        state.prompt_key = Button::use;
      } else if (logic.m_heli_bucket_dumping) {
        m_prompts.keyed = "Dropping water!  (E: close valve)";
        m_prompts.unkeyed = "Dropping water!";
        state.prompt_key = std::nullopt;
      } else if (logic.m_heli_bucket_scooping) {
        m_prompts.keyed = pct >= 100
                            ? "Water bucket full! Fly over fire to drop"
                            : "Filling water bucket...";
        m_prompts.unkeyed = m_prompts.keyed;
        state.prompt_key = std::nullopt;
      } else if (pct >= 5) {
        m_prompts.keyed =
          "Drop water (" + std::to_string (pct) + "% full)  (R: stow)";
        m_prompts.unkeyed = "Drop water";
        state.prompt_key = Button::use;
      } else {
        m_prompts.keyed = "Dip bucket in water to fill  (R: stow)";
        m_prompts.unkeyed = "Dip bucket in water to fill";
        state.prompt_key = std::nullopt;
      }
      state.prompt_keyed = m_prompts.keyed.c_str ();
      state.prompt_unkeyed = m_prompts.unkeyed.c_str ();
    }
    // Adventure keeps winter gear in the pack. In direct control offer
    // it at rest and keep the touch button during a glide.
    const auto& walker = w.session.walker ();
    state.using_gamepad = using_gamepad;
    const auto gear = winter_gear (w.session, w.ground);
    state.winter_gear = gear.has_value ();
    if (gear && !w.point_scan && !state.prompt_keyed && walker.grounded () &&
        walker.state ().stride_speed < .28f * u::m / u::s) {
      state.prompt_key = Button::pogo;
      state.prompt_keyed =
        walker.on_runners () ? "Change gear" : WheelAction (*gear).name ();
      state.prompt_unkeyed = state.prompt_keyed;
    }
    // What the fire, hammock, and vehicle-equipment keys do without a prompt
    // of their own, offered as buttons on touch hosts
    // (platform::offer_actions).
    const auto add_offer = [&] (Button button,
                                std::string label,
                                std::optional<Affordance> action = {}) {
      if (label.empty () || state.button_offer_count >=
                              static_cast<int> (state.button_offers.size ()))
        return;
      const int slot = state.button_offer_count++;
      m_prompts.offer_labels[static_cast<std::size_t> (slot)] =
        std::move (label);
      state.button_offers[static_cast<std::size_t> (slot)] = {
        .button = button,
        .label =
          m_prompts.offer_labels[static_cast<std::size_t> (slot)].c_str (),
        .action = action,
      };
    };
    const bool fire = w.session.logic ().m_camp.fire;
    for (const Affordance& a : here)
      switch (a.verb) {
      case Verb::start_supper:
        if (state.prompt_key != Button::fire)
          add_offer (Button::fire, worded (a, w).first, a);
        break;
      case Verb::steam_stones:
        add_offer (Button::use, "Stand up");
        break;
      case Verb::visit_riga:
        if (w.session.logic ().m_camp.resting)
          add_offer (Button::use, "Stand up");
        else if (a.activity == RigaAction::sand && a.button &&
                 state.prompt_key != a.button)
          add_offer (*a.button, worded (a, w).first, a);
        else if (a.activity == RigaAction::irrigate && a.button &&
                 state.prompt_key != a.button)
          add_offer (
            *a.button,
            irrigation_play::button_label (w.session.logic ().m_riga, a),
            a);
        else if (a.prompted && a.button == Button::fire &&
                 state.prompt_key != a.button)
          add_offer (Button::fire, worded (a, w).first);
        break;
      case Verb::take_down_hammock:
        state.can_take_down = true;
        break;
      case Verb::douse_fire:
        state.can_douse_fire = true;
        break;
      case Verb::tend_beacon:
        if (w.session.logic ().m_beacons[a.object].burning ())
          state.can_douse_fire = true;
        else
          state.can_light_fire = !a.refused;
        break;
      case Verb::light_fire:
        // A fire burning elsewhere is moved only by its own key.
        state.can_light_fire = !a.refused && !fire;
        break;
      case Verb::water_cannon:
      case Verb::toggle_lights:
      case Verb::harvester_cut:
      case Verb::harvester_load:
      case Verb::harvester_drop:
      case Verb::rally_turbo:
      case Verb::garbage_compact:
      case Verb::timber_crane:
      case Verb::crane_set_up:
      case Verb::crane_lower:
      case Verb::crane_pack_up:
      case Verb::plane_smoke:
      case Verb::monster_nitro:
      case Verb::ice_cream_party:
      case Verb::shuttle_burn:
      case Verb::shuttle_bay:
      case Verb::shuttle_chute:
      case Verb::police_beacons:
      case Verb::deploy_bucket:
      case Verb::drop_water:
      case Verb::stow_bucket:
      case Verb::drop_hose:
        if (a.button && !a.refused)
          add_offer (*a.button, worded (a, w).first);
        break;
      default:
        break;
      }
    if (w.session.holding_fire_hose ())
      add_offer (Button::use, "Fire hose");
  }

  void HeadsUp::draw_trail_map (const HudWorld& w,
                                render::DrawList& dl,
                                points_t width,
                                points_t height,
                                const position_t& subject,
                                direction_t heading) const {
    if (width < 480.0f * u::pt || height < 360.0f * u::pt)
      return;
    const terrain::TerrainDomain& grid = w.world.trails ().domain;
    const auto& alignment = w.world.trails ().alignment.points;
    if (alignment.size () < 2)
      return;
    const meters_t period_x =
      grid.width () * (grid.spacing_x ()).numerical_value_in (moppe::u::m) *
      u::m;
    const meters_t period_z =
      grid.height () * (grid.spacing_z ()).numerical_value_in (moppe::u::m) *
      u::m;
    const meters_t home_x = x_of (alignment.front ());
    const meters_t home_z = z_of (alignment.front ());
    const auto wrap_delta = [] (meters_t delta, meters_t period) {
      if (delta > period * 0.5f)
        delta -= period;
      if (delta < -period * 0.5f)
        delta += period;
      return delta;
    };
    // A stretch of the trail from its home, east and south.
    struct Stretch {
      meters_t x, z;
    };
    const auto relative_alignment = [&] (const plan_position_t& point) {
      return Stretch { x_of (point) - home_x, z_of (point) - home_z };
    };

    Stretch low { 0.0f * u::m, 0.0f * u::m };
    Stretch high { 0.0f * u::m, 0.0f * u::m };
    for (const plan_position_t& alignment_point : alignment) {
      const Stretch point = relative_alignment (alignment_point);
      low.x = std::min (low.x, point.x);
      low.z = std::min (low.z, point.z);
      high.x = std::max (high.x, point.x);
      high.z = std::max (high.z, point.z);
    }
    const meters_t world_span =
      std::max ({ high.x - low.x, high.z - low.z, 100.0f * u::m }) * 1.16f;
    const meters_t center_x = 0.5f * (low.x + high.x);
    const meters_t center_z = 0.5f * (low.z + high.z);
    const points_t map_size = std::min (154.0f * u::pt, height * 0.24f);
    const points_t map_x = 12.0f * u::pt;
    const points_t map_y = height - map_size - 12.0f * u::pt;
    const points_t inset = 9.0f * u::pt;
    const auto scale = (map_size - 2.0f * inset) / world_span;
    // Where a stretch falls on the map; floats, the DrawList's vertices.
    struct OnMap {
      float x, y;
    };
    const auto map_point = [&] (const Stretch& point) {
      return OnMap {
        points_value (map_x + map_size * 0.5f + (point.x - center_x) * scale),
        points_value (map_y + map_size * 0.5f - (point.z - center_z) * scale)
      };
    };
    // The map's frame, as the DrawList takes it.
    const float left = points_value (map_x), top = points_value (map_y);
    const float size = points_value (map_size);

    const render::ui::Overlay overlay (dl);
    // Keep the map field opaque. With frame interpolation, a translucent
    // HUD field is first composited over the current rendered scene and
    // then decomposited by MetalFX for the generated midpoint. Fast
    // ground motion makes that reconstruction visibly pulse in flight.
    dl.color (0.01f, 0.025f, 0.035f, 1.0f);
    dl.begin (render::Prim::Quads);
    dl.vertex (left, top);
    dl.vertex (left + size, top);
    dl.vertex (left + size, top + size);
    dl.vertex (left, top + size);
    dl.end ();
    dl.color (0.22f, 0.42f, 0.46f, 0.9f);
    dl.line (left, top, left + size, top, 1.0f);
    dl.line (left + size, top, left + size, top + size, 1.0f);
    dl.line (left + size, top + size, left, top + size, 1.0f);
    dl.line (left, top + size, left, top, 1.0f);

    dl.color (1.0f, 0.58f, 0.12f, 0.96f);
    for (std::size_t point = 0; point < alignment.size (); ++point) {
      const Stretch a = relative_alignment (alignment[point]);
      Stretch b =
        relative_alignment (alignment[(point + 1) % alignment.size ()]);
      b.x = a.x + wrap_delta (b.x - a.x, period_x);
      b.z = a.z + wrap_delta (b.z - a.z, period_z);
      const OnMap ma = map_point (a);
      const OnMap mb = map_point (b);
      dl.line (ma.x, ma.y, mb.x, mb.y, 2.4f);
    }

    const OnMap home_map = map_point ({ 0.0f * u::m, 0.0f * u::m });
    dl.color (1.0f, 0.9f, 0.45f, 1.0f);
    dl.begin (render::Prim::Quads);
    dl.vertex (home_map.x - 3.0f, home_map.y - 3.0f);
    dl.vertex (home_map.x + 3.0f, home_map.y - 3.0f);
    dl.vertex (home_map.x + 3.0f, home_map.y + 3.0f);
    dl.vertex (home_map.x - 3.0f, home_map.y + 3.0f);
    dl.end ();

    const plan_position_t at = plan (subject);
    const Stretch relative_subject { wrap_delta (x_of (at) - home_x, period_x),
                                     wrap_delta (z_of (at) - home_z,
                                                 period_z) };
    OnMap player = map_point (relative_subject);
    player.x = std::clamp (player.x, left + 5.0f, left + size - 5.0f);
    player.y = std::clamp (player.y, top + 5.0f, top + size - 5.0f);
    // The way the subject faces on the ground: the arrow's floats.
    Vec3 ahead = direction_value (heading);
    ahead[1] = 0.0f;
    if (length2 (ahead) < 1e-5f)
      ahead = Vec3 (0, 0, 1);
    ahead = normalized (ahead);
    const Vec3 side (-ahead[2], 0, ahead[0]);
    dl.color (0.35f, 0.95f, 1.0f, 1.0f);
    dl.begin (render::Prim::Triangles);
    dl.vertex (player.x + ahead[0] * 7.0f, player.y - ahead[2] * 7.0f);
    dl.vertex (player.x - ahead[0] * 4.0f + side[0] * 4.0f,
               player.y + ahead[2] * 4.0f - side[2] * 4.0f);
    dl.vertex (player.x - ahead[0] * 4.0f - side[0] * 4.0f,
               player.y + ahead[2] * 4.0f + side[2] * 4.0f);
    dl.end ();
  }

  void HeadsUp::add_fishing_readings (HudState& state, const HudWorld& w) {
    const Fishing& fishing = w.session.logic ().m_fishing;
    const Creel& creel = fishing.creel;
    state.fish_total = creel.kept ();
    if (fishing.line.phase == Line::Phase::biting) {
      const auto age =
        seconds_between (w.session.logic ().m_total_time, fishing.line.since);
      state.strike_left =
        quantity_cast<proportion> ((strike_seconds - age) / strike_seconds);
    }
    const seconds_t since =
      seconds_between (w.session.logic ().m_total_time, creel.last_time);
    if (since < 5.0f * u::s) {
      const std::string name = fish_name (creel.last.kind);
      if (creel.last_lost) {
        m_prompts.catch_note = "It got away.";
      } else {
        state.caught = creel.last;
        const bool vowel =
          !name.empty () && std::string_view ("AEIOUaeiou").find (name[0]) !=
                              std::string_view::npos;
        m_prompts.catch_note = (vowel ? "An " : "A ") + name + ", " +
                               std::to_string (static_cast<int> (std::lround (
                                 100.0f * meters_value (creel.last.length)))) +
                               " cm!";
      }
      state.catch_note = m_prompts.catch_note.c_str ();
      state.catch_age = since;
    }
  }

  void HeadsUp::add_camp_readings (HudState& state, const HudWorld& w) {
    const Camp& camp = w.session.logic ().m_camp;
    state.resting = camp.resting;
    state.garden_seat =
      camp.resting && camp.place_rest.kind == PlaceRest::Kind::bench &&
      w.places.market &&
      w.places.market->garden_seat (camp.place_rest.seat, w.places.period);
    state.bench_clock = camp.resting && w.session.orbit &&
                        camp.place_rest.kind == PlaceRest::Kind::bench &&
                        w.around.day_pace > day_pace_t {};
    state.fast_clock = w.session.logic ().m_day_haste > 2.f * scale_factor[one];
    const auto now = w.session.logic ().m_total_time;
    if (!camp.resting && w.session.logic ().m_doing == Doing::on_foot ()) {
      state.cooking = pan_focus (camp.pan, now);
      state.frying = pan_cooked (camp.pan, now);
    }
    state.clock = w.sky.clock;
    state.meal_age = seconds_between (now, camp.ate_time);
    state.ate_fish = camp.ate_fish;
    state.ate_eggs = camp.ate_eggs > 0;
    state.ate_mushrooms = camp.ate_count > 0;
    state.burnt = camp.ate_cooked > 1.4f * proportion[one];
    // What Space and F do here, and what can be done about the camp
    // without a prompt for it (HudState::thumb).
    if (w.session.logic ().m_doing != m_prompts.thumb_mode) {
      m_prompts.thumb_mode = w.session.logic ().m_doing;
      m_prompts.thumb_from = w.session.logic ().m_total_time;
    }
    // The bike's jets and the boat's tied-back governor are prompted
    // for a while after getting on, until they have been tried once.
    const bool afloat =
      w.session.logic ().m_doing == Doing::driving (Machine::boat);
    const bool boosts =
      w.session.logic ().m_doing == Doing::driving (Machine::bike) || afloat;
    if (boosts && w.session.logic ().m_controls.boost > 0.1f * proportion[one])
      m_prompts.boost_tried[afloat] = true;
    state.thumb_hint = boosts && !m_prompts.boost_tried[afloat] &&
                       w.session.logic ().m_total_time - m_prompts.thumb_from <
                         15.0 * si::second;
    // The wheelie is prompted once the jets' prompt is done with, for
    // half a minute after getting on, until one has been ridden.
    if (w.session.logic ().m_doing == Doing::driving (Machine::bike) &&
        w.session.bike ().wheeling ())
      m_prompts.wheelie_tried = true;
    state.wheelie_hint =
      w.session.logic ().m_doing == Doing::driving (Machine::bike) &&
      !state.thumb_hint && !m_prompts.wheelie_tried &&
      w.session.logic ().m_total_time - m_prompts.thumb_from <
        45.0 * si::second;
    switch (w.session.logic ().m_doing.way) {
    case Doing::Way::foot:
      if (!camp.resting) {
        state.swimming = w.session.walker ().swimming ();
        state.submerged =
          w.session.walker ().state ().swim == Walker::Swim::submerged;
        state.thumb = state.swimming ? "Swim up" : "Jump";
        state.can_mount_pogo = w.session.can_mount_pogo ();
      }
      break;
    case Doing::Way::glider:
      state.thumb = "Flare";
      break;
    case Doing::Way::pogo:
      state.thumb = "Super bounce";
      state.dismount = "Get off";
      state.thumb_hint =
        w.session.logic ().m_total_time - m_prompts.thumb_from <
        10.0 * si::second;
      break;
    case Doing::Way::parachute:
      state.thumb = "Flare";
      state.dismount = "Cut away";
      break;
    case Doing::Way::passenger:
      state.dismount = "Step out";
      break;
    case Doing::Way::train:
    case Doing::Way::market:
    case Doing::Way::ferry:
    case Doing::Way::bus:
      state.dismount = "Get off";
      break;
    case Doing::Way::driving: {
      const Machine machine = w.session.logic ().m_doing.machine;
      const MachineKind& kind = machine_kind (machine);
      state.thumb = kind.thumb;
      state.dismount = kind.leave;
      state.skids = kind.skids;
      state.wheelies = kind.wheelies;
      if (operating_crane (w.session)) {
        state.thumb = "Raise hook";
        if (w.session.logic ().m_equip.crane_truck.load)
          state.dismount = "Let go";
        else if (const auto beside = crane_load_within_reach (w.session);
                 beside && crane_can_lift (w.session, *beside))
          state.dismount = "Hook on";
      }
      if (kind.medium != Medium::air)
        break;
      state.flying = true;
      state.can_step_out = w.session.can_step_out_of_aircraft ();
      if (machine == Machine::helicopter && w.session.logic ().m_sling.hooked)
        state.dismount = "Let go";
      else if (machine == Machine::helicopter && w.session.hook_within_reach ())
        state.dismount = "Hook on";
      else if (!state.can_step_out)
        state.dismount = "Jump out";
      break;
    }
    }
  }

  void HeadsUp::add_waymark (HudState& state,
                             const FrameView& frame,
                             points_t width,
                             points_t height,
                             const char* name,
                             std::uint64_t who,
                             const position_t& at,
                             meters_t near,
                             meters_t far,
                             const DisplayColor& tint,
                             meters_t vanish) {
    if (state.waymark_count >= static_cast<int> (state.waymarks.size ()))
      return;
    const FrameCamera& camera = frame.camera;
    // The way to it from the eye, in the camera's frame below: the
    // projection's local arithmetic, in metres.
    const displacement_t to =
      quantity_cast<isq::displacement> (at - camera.position);
    const meters_t metres = to.magnitude ();
    // Fading in past `near`, and out again toward `vanish`, if set.
    constexpr magnitude_t none = 0.0f * one, all = 1.0f * one;
    const magnitude_t near_fade =
      far > near ? std::clamp ((metres - near) / (far - near), none, all)
                 : (metres >= near ? all : none);
    const opacity_t shown =
      near_fade.numerical_value_in (one) *
      (vanish > 0.0f * u::m
         ? std::clamp ((vanish - metres) / (0.25f * vanish), none, all)
             .numerical_value_in (one)
         : 1.0f) *
      opacity[one];
    if (shown <= 0.0f * opacity[one])
      return;
    const meters_t across =
      dot (displacement_value (to), direction_value (camera.right)) * u::m;
    const meters_t above =
      dot (displacement_value (to), direction_value (camera.up)) * u::m;
    const meters_t ahead =
      dot (displacement_value (to), direction_value (camera.frame_forward)) *
      u::m;
    const scale_factor_t half =
      tan (0.5f * camera.field_of_view) * scale_factor[one];
    HudState::Waymark mark;
    mark.name = name;
    mark.who = who;
    mark.position = at;
    mark.metres = metres;
    mark.alpha = shown;
    // A town is a landmark on our way. Let it slip away behind the eye.
    // Companions and explicit destinations still point back off screen.
    if (who == HudState::Waymark::Place) {
      if (ahead <= meters_t {})
        return;
      mark.alpha *=
        band (0.f * u::m, .28f * metres, ahead).numerical_value_in (one);
    }
    mark.colour = tint;
    // Where it falls in the frame, -1..1 across and up.
    const meters_t frustum_y = ahead * half.numerical_value_in (one);
    const meters_t frustum_x =
      frustum_y * camera.aspect.numerical_value_in (one);
    const bool projectable = ahead > 0.1f * u::m && frustum_x > 1e-4f * u::m &&
                             frustum_y > 1e-4f * u::m;
    const magnitude_t x = projectable ? across / frustum_x : 0.0f * one;
    const magnitude_t y = projectable ? above / frustum_y : 0.0f * one;
    constexpr radians_t down = -0.5f * PI * u::rad;
    if (projectable && abs (x) < 0.86f * one && abs (y) < 0.80f * one) {
      // In view: a small arrow over it, pointing down at it.
      mark.in_view = true;
      mark.x = (0.5f + 0.5f * scalar_value (x)) * width;
      mark.y = (0.5f - 0.5f * scalar_value (y)) * height - 12.0f * u::pt;
      mark.angle = down;
    } else {
      // Out of view: at the edge, toward where turning would find it.
      radians_t angle = libm::atan2 (above, across);
      if (abs (across) + abs (above) < 1e-3f * u::m)
        angle = down;
      mark.angle = angle;
      mark.x = 0.5f * width + 0.43f * width * libm::cos (angle);
      mark.y = 0.5f * height - 0.40f * height * libm::sin (angle);
    }
    state.waymarks[state.waymark_count++] = mark;
  }

  void HeadsUp::add_waymarks (HudState& state,
                              const HudWorld& w,
                              const FrameView& frame,
                              points_t width,
                              points_t height,
                              std::span<const WildfireCluster> fires) {
    const GameLogicState& logic = w.session.logic ();
    const Doing mode = logic.m_doing;
    const DisplayColor pale (0.96f, 0.96f, 0.96f);
    const plan_extent_t world_period = w.ground.period ();
    const std::uint64_t my_id = w.company.link ? w.company.link->player () : 0;
    for (std::size_t i = 0; i < w.company.peers.size (); ++i) {
      const RemotePeer& peer = w.company.peers[i];
      if (!peer.snapshot ||
          sharing_ride_with (logic, my_id, peer, *peer.snapshot))
        continue;
      const CompanionSnapshot& theirs = *peer.snapshot;
      const auto location = w.company.locate (w.session, theirs);
      if (!location)
        continue;
      position_t at = terrain::nearest_image (
        location->position, frame.camera.position, world_period);
      if (auto machine = driven_machine (theirs.mode))
        at += quantity_cast<isq::position_vector> (displacement (
          0.f * u::m, machine_kind (*machine).driver_mark, 0.f * u::m));
      // Vivid jacket colour so even young players spot a companion at a glance.
      const DisplayColor jacket =
        mix_display (figure::jacket_colour (peer.outfit, pale),
                     pale,
                     0.12f * blend_weight[one]);
      const int before_count = state.waymark_count;
      add_waymark (state,
                   frame,
                   width,
                   height,
                   outfit_name (peer.outfit),
                   HudState::Waymark::companion (i),
                   at + quantity_cast<isq::position_vector> (
                          displacement (0.0f * u::m, 2.0f * u::m, 0.0f * u::m)),
                   4.0f * u::m,
                   10.0f * u::m,
                   jacket);
      if (state.waymark_count > before_count) {
        if (const std::optional<Machine> ridden = driven_machine (theirs.mode))
          state.waymarks[before_count].riding = HudState::Waymark::of (*ridden);
      }
    }
    // The nearest named place, while it is near but not yet reached.
    {
      const terrain::RoadNetwork& roads = w.world.roads ();
      const plan_position_t here = plan (frame.hud.subject_position);
      const plan_extent_t period = map.period ();
      const char* name = nullptr;
      meters_t nearest = place_waymark;
      plan_position_t found = plan_position (0.0f, 0.0f);
      for (std::size_t p = 0;
           p < roads.places.size () && p < w.place_names.size ();
           ++p) {
        const terrain::RoadPlace& place = roads.places[p];
        if (place.kind == terrain::RoadPlace::Kind::Trailhead)
          continue;
        const plan_position_t& at = place.at;
        const meters_t dx =
          terrain::minimum_image_delta (meters_value (x_of (at) - x_of (here)),
                                        meters_value (x_of (period))) *
          u::m;
        const meters_t dz =
          terrain::minimum_image_delta (meters_value (z_of (at) - z_of (here)),
                                        meters_value (z_of (period))) *
          u::m;
        if (const meters_t metres = libm::hypot (dx, dz); metres < nearest) {
          nearest = metres;
          name = w.place_names[p].c_str ();
          found = plan_position (x_of (here) + dx, z_of (here) + dz);
        }
      }
      if (name)
        add_waymark (state,
                     frame,
                     width,
                     height,
                     name,
                     HudState::Waymark::Place,
                     terrain::at_elevation (
                       found, w.ground.elevation (found) + 4.0f * u::m),
                     40.0f * u::m,
                     70.0f * u::m,
                     DisplayColor (1.0f, 0.86f, 0.55f),
                     place_waymark);
    }
    // Keep the landscape clear while travelling. A glance picks out
    // one nearby machine. On foot the scan uncovers a few more, each
    // as the ring passes. Public transport keeps the window clear.
    const play_time_t now = logic.m_total_time;
    state.scanning_vehicles =
      mode == Doing::on_foot () && w.scan && w.scan->showing (now);
    const int first = state.waymark_count;
    for (int i = 0; !mode.on_transit () && i < machine_count; ++i) {
      const Machine machine = static_cast<Machine> (i);
      if (driven_machine (mode) == machine ||
          (machine == Machine::bike && w.session.can_drop_bike ()) ||
          (machine == Machine::jeep && w.session.jeep_in_pickup ()))
        continue;
      const position_t near =
        terrain::nearest_image (w.session.machine_body (machine).position,
                                frame.camera.position,
                                world_period);
      const proportion_t strength =
        state.scanning_vehicles ? w.scan->shown_at (near, world_period, now)
                                : 1.0f * proportion[one];
      if (strength <= 0.0f * proportion[one])
        continue;
      const int before = state.waymark_count;
      const position_t above =
        near + quantity_cast<isq::position_vector> (displacement (
                 0.0f * u::m, machine_kind (machine).mark_height, 0.0f * u::m));
      add_waymark (state,
                   frame,
                   width,
                   height,
                   "",
                   HudState::Waymark::of (machine),
                   above,
                   state.scanning_vehicles ? 2.0f * u::m : 12.0f * u::m,
                   state.scanning_vehicles ? 6.0f * u::m : 24.0f * u::m,
                   pale,
                   120.0f * u::m);
      if (state.waymark_count > before) {
        auto& mark = state.waymarks[before];
        if (state.scanning_vehicles && w.point_scan &&
            (mark.in_view || w.point_scan->mark (machine)))
          --state.waymark_count;
        else
          mark.alpha *= strength.numerical_value_in (one);
      }
    }
    const auto fleet =
      std::span (state.waymarks).subspan (first, state.waymark_count - first);
    state.waymark_count =
      first +
      m_vehicle_waymarks.select (fleet, width, height, state.scanning_vehicles);

    // Keep a single fire bearing. Extend its reach while firefighting.
    if (!fires.empty ()) {
      const bool bucket =
        mode == Doing::driving (Machine::helicopter) && logic.m_heli_bucket;
      const bool in_truck = mode == Doing::driving (Machine::fire_truck) ||
                            w.session.holding_fire_hose ();
      const meters_t reach = bucket     ? 3500.0f * u::m
                             : in_truck ? 2500.0f * u::m
                                        : 450.0f * u::m;
      std::optional<position_t> fire;
      meters_t nearest = reach;
      for (const WildfireCluster& c : fires) {
        const position_t near = terrain::nearest_image (
          c.center, frame.camera.position, world_period);
        const meters_t distance = (near - frame.camera.position).magnitude ();
        if (distance < nearest) {
          fire = near;
          nearest = distance;
        }
      }
      if (fire) {
        const auto lift =
          in_truck ? std::clamp (.11f * nearest, 4.f * u::m, 14.f * u::m)
                   : 14.f * u::m;
        add_waymark (state,
                     frame,
                     width,
                     height,
                     "forest fire",
                     HudState::Waymark::Wildfire,
                     *fire + quantity_cast<isq::position_vector> (
                               displacement (0.0f * u::m, lift, 0.0f * u::m)),
                     (in_truck ? 6.f : 35.f) * u::m,
                     (in_truck ? 16.f : 80.f) * u::m,
                     DisplayColor (1.0f, 0.48f, 0.14f),
                     reach);
      }
    }
    if (w.terminal && w.terminal->track ().active) {
      const RadarTrack& tr = w.terminal->track ();
      const position_t near = terrain::nearest_image (
        tr.target_position, frame.camera.position, world_period);
      add_waymark (state,
                   frame,
                   width,
                   height,
                   tr.name.c_str (),
                   HudState::Waymark::RadarTarget,
                   near + quantity_cast<isq::position_vector> (displacement (
                            0.0f * u::m, 6.0f * u::m, 0.0f * u::m)),
                   15.0f * u::m,
                   32.0f * u::m,
                   tr.color);
    }
  }

  HudState HeadsUp::hud_state_for (const FrameHud& reading) {
    HudState state;
    state.speed = reading.speed;
    state.boost_ready = reading.boost_ready;
    state.health = reading.health;
    state.odometer = reading.odometer;
    state.lives = reading.lives;
    state.stars = reading.stars;
    state.score = reading.score;
    state.airtime = reading.airtime;
    state.spin = reading.spin;
    state.landed_airtime = reading.landed_airtime;
    state.landed_spin = reading.landed_spin;
    state.landed_points = reading.landed_points;
    state.landed_clean = reading.landed_clean;
    state.landed_age = reading.landed_age;
    state.wheelie = reading.wheelie;
    state.last_wheelie = reading.last_wheelie;
    state.last_wheelie_points = reading.last_wheelie_points;
    state.best_wheelie = reading.best_wheelie;
    state.wheelie_age = reading.wheelie_age;
    state.on_foot = reading.on_foot;
    state.gliding = reading.gliding;
    state.vertical_speed = reading.vertical_speed;
    state.frame_time = reading.frame_time;
    state.heading = reading.heading;
    return state;
  }

  void HeadsUp::add_basket_readings (HudState& state, const HudWorld& w) {
    const Basket& basket = w.session.logic ().m_basket;
    state.basket_total =
      basket.total () + basket.eggs + basket.blueberries + basket.apples;
    state.reached_name =
      basket.last_egg ? "egg" : mushroom_name (basket.last_kind);
    state.reached_age =
      seconds_between (w.session.logic ().m_total_time, basket.last_reach_time);
    state.reached_refused = basket.last_refused;
    if (!basket.last_egg)
      state.reached_kind = basket.last_kind;
  }

  namespace {
    MapStructures collect_map_structures (const WorldLayout& sites) {
      const auto& places = sites.layout;
      const auto& base = sites.base;
      const auto& rail = sites.rail;
      MapStructures out;
      const auto plan_dir = [] (direction_t d) {
        const Vec3 v = direction_value (d);
        const float n = std::hypot (v[0], v[2]);
        return plan_unit_direction (n > 1e-5f ? Vec2 (v[0] / n, v[2] / n)
                                              : Vec2 (0.0f, 1.0f));
      };
      const auto add_building = [&] (const Building& b) {
        const auto half = footing_half_size (b.kind);
        out.footprints.push_back ({
          .center = plan (b.at),
          .forward = plan_dir (b.forward),
          .half_width = x_of (half),
          .half_length = z_of (half),
          .kind = MapStructures::Footprint::Kind::Building,
        });
      };
      const auto add_jetty = [&] (const Jetty& j) {
        if (j.length <= 0.0f * u::m)
          return;
        const plan_direction_t dir = plan_dir (j.out);
        const plan_position_t mid =
          plan (j.root) + along (dir, 0.5f * j.length);
        out.footprints.push_back ({
          .center = mid,
          .forward = dir,
          .half_width = std::max (j.half_width, 1.2f * u::m),
          .half_length = 0.5f * j.length,
          .kind = MapStructures::Footprint::Kind::Pier,
        });
      };
      for (const Farm& farm : places.farms)
        for (const Building& b : farm.buildings)
          add_building (b);
      if (places.landing)
        add_jetty (places.landing->jetty);
      if (const auto& hut = sites.sauna) {
        namespace room = sauna_layout;
        out.footprints.push_back ({
          .center = plan (hut->world (
            displacement (.5f * (room::east - room::half_width), {}, {}))),
          .forward = plan_dir (hut->forward),
          .half_width = .5f * (room::half_width + room::east),
          .half_length = room::half_depth,
          .kind = MapStructures::Footprint::Kind::Building,
        });
        add_jetty ({ .root = hut->world (
                       displacement (room::landing_x, {}, room::deck_end)),
                     .out = hut->forward,
                     .length = hut->landing,
                     .half_width = room::landing_half_width });
      }
      for (const Jetty& stage : places.stages)
        add_jetty (stage);
      if (base.garage.valid)
        out.footprints.push_back ({
          .center = plan (base.garage.at),
          .forward = plan_dir (base.garage.forward),
          .half_width = garage_half_width,
          .half_length = garage_half_depth,
          .kind = MapStructures::Footprint::Kind::Building,
        });
      if (base.vehicle_garage.valid)
        out.footprints.push_back ({
          .center = plan (base.vehicle_garage.at),
          .forward = plan_dir (base.vehicle_garage.forward),
          .half_width = vehicle_garage_half_width,
          .half_length = vehicle_garage_half_depth,
          .kind = MapStructures::Footprint::Kind::Building,
        });
      if (base.launch_site.valid)
        out.footprints.push_back ({
          .center = plan (base.launch_site.at),
          .forward = plan_dir (base.launch_site.forward),
          .half_width = base.launch_site.half_extent,
          .half_length = base.launch_site.half_extent,
          .kind = MapStructures::Footprint::Kind::Pad,
        });
      if (base.nasa_site.valid)
        out.footprints.push_back ({
          .center = plan (base.nasa_site.at),
          .forward = plan_dir (base.nasa_site.forward),
          .half_width = base.nasa_site.half_extent,
          .half_length = base.nasa_site.half_extent,
          .kind = MapStructures::Footprint::Kind::Pad,
        });
      if (base.house.valid)
        add_building (base.house.building);
      if (base.runway.valid) {
        const plan_direction_t dir = plan_dir (base.runway.forward);
        out.footprints.push_back ({
          .center =
            plan (base.runway.start) + along (dir, 0.5f * base.runway.length),
          .forward = dir,
          .half_width = base.runway.half_width,
          .half_length = 0.5f * base.runway.length,
          .kind = MapStructures::Footprint::Kind::Runway,
        });
      }
      if (base.helipad.valid)
        out.footprints.push_back ({
          .center = plan (base.helipad.at),
          .half_width = base.helipad.radius,
          .half_length = base.helipad.radius,
          .kind = MapStructures::Footprint::Kind::Helipad,
        });
      using Kind = MapStructures::Footprint::Kind;
      const auto footprint = [&] (const RigaFrame& frame,
                                  int x,
                                  int z,
                                  int w,
                                  int d,
                                  Kind kind = Kind::Building) {
        constexpr auto mm = .001f * u::m;
        out.footprints.push_back ({
          .center = plan (frame.world (displacement (x * mm, {}, z * mm))),
          .forward = plan_dir (frame.forward),
          .half_width = w * mm / 2,
          .half_length = d * mm / 2,
          .kind = kind,
        });
      };
      if (const auto& site = sites.riga.fukusima) {
        footprint (site->sauna, 4640, -3316, 16240, 6632);
        footprint (site->container, 0, 1530, 6200, 5620);
        footprint (site->bus, 2440, 0, 10500, 6012);
        footprint (site->treehouse, 0, 0, 4800, 6250);
        footprint (site->bar, 0, 1820, 6500, 3420);
        if (site->waterfront) {
          footprint (site->pier, 0, 0, 4500, 4460, Kind::Pier);
          const auto jetty = plan (site->pier.at) - plan (site->steps.at);
          add_jetty ({ .root = site->steps.at,
                       .out = site->steps.forward,
                       .length = length (jetty) - 2.f * u::m,
                       .half_width = 1.f * u::m });
        }
      }
      if (const auto& site = sites.riga.hola) {
        footprint (site->plot, -15000, -8000, 7700, 7700);
        footprint (site->plot, 5000, -8000, 7700, 7700);
        footprint (site->plot, -17000, 2600, 9000, 9000);
        footprint (site->plot, -7150, 13875, 11400, 6250);
        footprint (site->plot, 17000, 14000, 9000, 3500);
      }
      if (const auto& site = sites.riga.kalna) {
        footprint (site->house, 0, 0, 7020, 11740);
        footprint (site->container, 0, 0, 2991, 2438);
        footprint (site->playhouse, 0, 0, 2050, 1980);
        footprint (site->tunnel, 0, 0, 3012, 1986);
      }
      for (const auto& lot : sites.city.footprints ())
        out.footprints.push_back ({
          .center = lot.center,
          .forward = plan_dir (lot.front),
          .half_width = x_of (lot.half_size),
          .half_length = z_of (lot.half_size),
          .kind = lot.paving ? Kind::Paving : Kind::Town,
          .material = lot.material,
        });
      if (!rail.empty ()) {
        for (meters_t s {}; s < rail.length (); s += MapStructures::rail_step) {
          out.railway.push_back (plan (rail.point (s)));
          out.railway_tunnel.push_back (rail.in_tunnel (s) ? 1 : 0);
        }
        out.railway.push_back (plan (rail.point (rail.length ())));
        out.railway_tunnel.push_back (rail.in_tunnel (rail.length ()) ? 1 : 0);
        // The boarding platform in railway.cc runs from -37 m to +25 m
        // along the line. Its centre sits 5.3 m left of the track.
        for (const auto& stop : rail.stops ()) {
          const auto f = plan_dir (stop.forward);
          const auto left = plan_unit_direction (
            Vec2 (plan_value (f).z (), -plan_value (f).x ()));
          out.footprints.push_back ({
            .center = plan (rail.point (stop.along)) +
                      along (left, 5.3f * u::m) - along (f, 6.f * u::m),
            .forward = f,
            .half_width = 3.5f * u::m,
            .half_length = 31.f * u::m,
            .kind = MapStructures::Footprint::Kind::Platform,
          });
        }
      }
      return out;
    }
  }

  void HeadsUp::install_map (render::Renderer& r,
                             const GeneratedWorld& world,
                             const WorldPlaces& sites,
                             std::span<const std::string> names,
                             std::span<const std::string> route_names,
                             ReliefMap sheet) {
    MOPPE_PROFILE_ZONE ("startup.install_map");
    m_map_structures = collect_map_structures (sites);
    m_atlas_ink = {};
    m_curve_bounds.build (world.rivers (), world.roads (), world.trails ());
    m_pen.reserve (m_curve_bounds);
    m_legend.survey (world, sites, names, route_names);
    map.set (r, std::move (sheet));
  }

  bool HeadsUp::market_map (const HudWorld& w) {
    if (!w.places.market)
      return false;
    const auto here = trade_here (w);
    if (const auto sheet =
          market::unfold (*w.places.market, here, w.places.period)) {
      map.focus (sheet->middle, sheet->width);
      return true;
    }
    return false;
  }

  void HeadsUp::Legend::survey (const GeneratedWorld& world,
                                const WorldPlaces& sites,
                                std::span<const std::string> names,
                                std::span<const std::string> routes) {
    using Mark = MapSheet::Mark;
    const auto on_map = [&] (position_t at) {
      return at.point_for (terrain::torus_origin, sites.layout.period);
    };
    places.clear ();
    stops.clear ();
    marks.clear ();
    tunnel_names.clear ();
    const auto& runs = world.trails ().downhills;
    places.reserve (names.size () + routes.size () + runs.size () + 16);
    for (const auto& run : runs) {
      places.push_back ({ .kind = Mark::Kind::Downhill,
                          .position = on_map (terrain::at_elevation (
                            run.points[run.start], run.heights[run.start])),
                          .colour = DisplayColor (.92f, .29f, .04f),
                          .name = run.name.c_str () });
    }
    // Mark every rock tunnel on the atlas with its length so players can spot
    // headland and mountain bores from the whole map and route straight to
    // them.
    {
      std::size_t tunnel_count = sites.rail.tunnels ().size ();
      for (const terrain::Road& road : world.roads ().roads)
        tunnel_count += road.tunnels.size ();
      tunnel_names.reserve (tunnel_count);
      for (const terrain::Road& road : world.roads ().roads) {
        if (road.tunnels.empty () ||
            road.heights.size () != road.points.size ())
          continue;
        for (const terrain::RoadTunnel& t : road.tunnels) {
          if (t.first >= t.last || t.last >= road.points.size ())
            continue;
          meters_t len = 0.0f * u::m;
          for (std::size_t k = t.first + 1; k <= t.last; ++k)
            len += hypot (road.points[k] - road.points[k - 1]);
          const std::size_t mid = (t.first + t.last) / 2;
          const int rounded =
            static_cast<int> (std::lround (meters_value (len) / 5.0f) * 5);
          tunnel_names.push_back ("Bergtunnel " + std::to_string (rounded) +
                                  " m");
          places.push_back ({ .kind = Mark::Kind::Place,
                              .position = on_map (terrain::at_elevation (
                                road.points[mid], road.heights[mid])),
                              .colour = DisplayColor (0.06f, 0.28f, 0.58f),
                              .name = tunnel_names.back ().c_str (),
                              .place = terrain::RoadPlace::Kind::Landing,
                              .max_span = 18000.0f * u::m });
        }
      }
      for (const BusLine::Tunnel& rt : sites.rail.tunnels ()) {
        const meters_t len = rt.end - rt.start;
        const meters_t mid_along = 0.5f * (rt.start + rt.end);
        const int rounded =
          static_cast<int> (std::lround (meters_value (len) / 5.0f) * 5);
        tunnel_names.push_back ("Järnvägstunnel " + std::to_string (rounded) +
                                " m");
        places.push_back ({ .kind = Mark::Kind::Place,
                            .position = on_map (sites.rail.point (mid_along)),
                            .colour = DisplayColor (0.06f, 0.36f, 0.42f),
                            .name = tunnel_names.back ().c_str (),
                            .place = terrain::RoadPlace::Kind::Landing,
                            .max_span = 18000.0f * u::m });
      }
    }
    stops.reserve (sites.bus.stops ().size ());
    for (const auto& visit : sites.orchard.visits)
      places.push_back (
        { .kind = Mark::Kind::Place,
          .position = on_map (at_height (visit.at, meters_t {})),
          .colour = DisplayColor (.46f, .21f, .09f),
          .name = visit.name });
    // Drop the pin in the clear entrance so that following the marker
    // approaches the yard on foot without crossing walls or water.
    if (const auto& site = sites.riga.fukusima)
      places.push_back ({ .kind = Mark::Kind::Music,
                          .position = on_map (site->arrival),
                          .colour = DisplayColor (.51f, .08f, .24f),
                          .name = "Fukušima" });
    if (const auto& site = sites.riga.hola)
      places.push_back ({ .kind = Mark::Kind::Sauna,
                          .position = on_map (site->arrival),
                          .colour = DisplayColor (.64f, .17f, .08f),
                          .name = "Hola Sauna" });
    if (const auto& site = sites.riga.kalna)
      places.push_back ({ .kind = Mark::Kind::Garden,
                          .position = on_map (site->arrival),
                          .colour = DisplayColor (.08f, .34f, .20f),
                          .name = "Kalna garden" });
    if (const auto& bay = sites.base.garage; bay.valid)
      places.push_back (
        { .kind = Mark::Kind::Place,
          .position =
            on_map (bay.driveway.empty ()
                      ? bay.at
                      : at_height (bay.driveway.back (), y_of (bay.at))),
          .colour = DisplayColor (.68f, .09f, .04f),
          .name = "Fire station",
          .max_span = 8500.f * u::m });
    if (const auto& dish = sites.base.vehicle_garage; dish.valid)
      places.push_back (
        { .kind = Mark::Kind::Place,
          .position =
            on_map (dish.driveway.empty ()
                      ? dish.at
                      : at_height (dish.driveway.back (), y_of (dish.at))),
          .colour = DisplayColor (.21f, .22f, .45f),
          .name = "Radar",
          .max_span = 8500.f * u::m });
    // The road network's places, by name; last, so drawn under the
    // rest.
    const terrain::RoadNetwork& roads = world.roads ();
    for (std::size_t p = 0; p < roads.places.size () && p < names.size ();
         ++p) {
      const terrain::RoadPlace& place = roads.places[p];
      const PlaceKind& kind = place_kind (place.kind);
      if (!kind.named)
        continue;
      const bool quiet = place.abandoned > age_t::zero ();
      places.push_back (
        { .kind = Mark::Kind::Place,
          .position = on_map (terrain::at_elevation (place.at, place.height)),
          .colour = quiet ? kind.quiet_ink : kind.ink,
          .name = names[p].c_str (),
          .place = place.kind });
    }
    // Named RouteGraph convivial centers, revealed progressively by zoom span.
    const terrain::RouteGraph& route_graph = world.route_graph ();
    for (std::size_t rp = 0;
         rp < route_graph.places.size () && rp < routes.size ();
         ++rp) {
      const terrain::RoutePlace& place = route_graph.places[rp];
      const std::string& rname = routes[rp];
      if (rname.empty ())
        continue;
      // Avoid duplicating a RoadPlace name already emitted above.
      if (std::ranges::find (names, rname) != names.end ())
        continue;
      using PK = terrain::PlaceKind;
      meters_t max_span = 0.0f * u::m;
      DisplayColor ink { 0.24f, 0.19f, 0.14f };
      switch (place.kind) {
      case PK::Village:
        max_span = 60000.0f * u::m;
        ink = DisplayColor (0.28f, 0.14f, 0.10f);
        break;
      case PK::Harbor:
        max_span = 60000.0f * u::m;
        ink = DisplayColor (0.10f, 0.34f, 0.54f);
        break;
      case PK::Crossroads:
        max_span = 24000.0f * u::m;
        ink = DisplayColor (0.34f, 0.22f, 0.12f);
        break;
      case PK::Waterfall:
      case PK::Beach:
        max_span = 16000.0f * u::m;
        ink = DisplayColor (0.12f, 0.40f, 0.58f);
        break;
      case PK::Pass:
      case PK::Summit:
        max_span = 16000.0f * u::m;
        ink = DisplayColor (0.38f, 0.25f, 0.18f);
        break;
      case PK::Campsite:
      case PK::Meadow:
      case PK::Garden:
      case PK::Trailhead:
        max_span = 5500.0f * u::m;
        ink = DisplayColor (0.24f, 0.34f, 0.20f);
        break;
      default:
        continue;
      }
      places.push_back (
        { .kind = Mark::Kind::RoutePlace,
          .position = on_map (terrain::at_elevation (place.at, place.height)),
          .colour = ink,
          .name = rname.c_str (),
          .max_span = max_span });
    }
    // A stop called after a place it stands at is named by the place.
    for (const BusStop& stop : sites.bus.stops ())
      stops.push_back (
        { .kind = Mark::Kind::BusStop,
          .position = stop.sign,
          .heading = stop.forward,
          .colour = DisplayColor (0.97f, 0.80f, 0.12f),
          .name = std::ranges::find (names, stop.name) != names.end ()
                    ? ""
                    : stop.name.c_str () });
  }

  std::span<const MapSheet::Mark>
  HeadsUp::map_marks (const HudWorld& w,
                      std::span<const WildfireCluster> fires) & {
    using Mark = MapSheet::Mark;
    const DisplayColor dark (0.09f, 0.09f, 0.10f);
    const auto on_map = [&] (const position_t& at) {
      return at.point_for (terrain::torus_origin, w.places.period);
    };
    const auto near_point =
      [&] (const position_t& a, const position_t& b, meters_t limit) {
        const plan_displacement_t d =
          terrain::torus_offset (plan (a), plan (b), w.places.period);
        return length (d) <= limit;
      };
    const auto parked_at_depot = [&] (const position_t& at) {
      if (!w.base)
        return false;
      if (w.base->vehicle_garage.valid &&
          near_point (at, w.base->vehicle_garage.at, 32.0f * u::m))
        return true;
      if (w.base->garage.valid &&
          near_point (at, w.base->garage.at, 20.0f * u::m))
        return true;
      return false;
    };
    // Walker, pin, camp, sauna, base, lake, ski run and three airfields.
    constexpr auto landmarks = 11;
    auto& marks = m_legend.marks;
    marks.clear ();
    auto capacity = landmarks + max_companions + machine_count + fires.size () +
                    w.bus.buses () + m_legend.places.size () +
                    m_legend.stops.size ();
    if (w.places.market)
      capacity +=
        5 + w.places.market->halls.size () + w.places.market->suppers.size () +
        w.places.market->errands.size () + 3 * w.places.market->hauls.size ();
    for (const auto* line : { w.around.rail, w.around.ferry })
      if (line)
        capacity += line->stops ().size () + line->buses ();
    marks.reserve (capacity);
    const GameLogicState& logic = w.session.logic ();
    const Doing mode = logic.m_doing;
    marks.push_back ({ .kind = Mark::Kind::Walker,
                       .position = on_map (w.session.subject_position ()),
                       .heading = w.session.subject_heading (),
                       .colour = dark,
                       .name = "" });
    marks.push_back ({ .kind = Mark::Kind::Place,
                       .position = on_map (gallery.line),
                       .colour = DisplayColor (.85f, .12f, .045f),
                       .name = "Shooting range",
                       .place = terrain::RoadPlace::Kind::Landing,
                       .max_span = 5000.f * u::m });
    const auto& landscape =
      wheel.placing ? wheel.settings->landscape : w.ground.world.landscape;
    for (const auto& pin : landscape.pins)
      marks.push_back ({ .kind = Mark::Kind::Waypoint,
                         .position = on_map (at_height (pin.at, meters_t {})),
                         .colour = DisplayColor (.45f, .10f, .62f),
                         .name = ActionWheel::site_action (pin.site).name () });
    if (const auto& wp = map.waypoint ()) {
      const auto& name = map.waypoint_name ();
      marks.push_back (
        { .kind = Mark::Kind::Waypoint,
          .position = on_map (at_height (*wp, 0.0f * u::m)),
          .colour = DisplayColor (0.76f, 0.14f, 0.11f),
          .name = name && !name->empty () ? name->c_str () : "waypoint",
          .keep_bearing = true });
    }
    // A response gets the first label slot, even on a chart that can
    // show only one name. Other travellers see incidents on the sheet.
    const bool responding = mode == Doing::driving (Machine::fire_truck) ||
                            w.session.holding_fire_hose ();
    for (const WildfireCluster& c : fires)
      marks.push_back ({ .kind = Mark::Kind::Wildfire,
                         .position = on_map (c.center),
                         .colour = DisplayColor (.88f, .14f, .032f),
                         .name = Mark::wildfire_name,
                         .keep_bearing = responding });
    const std::uint64_t my_id = w.company.link ? w.company.link->player () : 0;
    for (const RemotePeer& peer : w.company.peers) {
      if (!peer.snapshot ||
          sharing_ride_with (logic, my_id, peer, *peer.snapshot))
        continue;
      const CompanionSnapshot& theirs = *peer.snapshot;
      const auto location = w.company.locate (w.session, theirs);
      if (!location)
        continue;
      marks.push_back ({ .kind = Mark::Kind::Companion,
                         .position = on_map (location->position),
                         .heading = location->heading,
                         .colour = figure::jacket_colour (peer.outfit, dark),
                         .name = outfit_name (peer.outfit),
                         .keep_bearing = true });
    }
    for_each_machine (w.session.fleet (), [&] (Machine m, const auto& body) {
      if (driven_machine (mode) == m ||
          (m == Machine::bike && w.session.can_drop_bike ()) ||
          (m == Machine::jeep && w.session.jeep_in_pickup ()))
        return;
      const auto& kind = machine_kind (m);
      const position_t pos = body.position ();
      const bool bike = m == Machine::bike || kind.pedalled;
      const std::string_view name = kind.name;
      marks.push_back (
        { .kind = bike ? Mark::Kind::Bike : Mark::Kind::Jeep,
          .position = on_map (pos),
          .colour = kind.map_colour,
          .name = name.starts_with ("the ") ? kind.name + 4 : kind.name,
          .at_depot = parked_at_depot (pos) });
    });
    const Camp& camp = w.session.logic ().m_camp;
    if (camp.hung || camp.fire)
      marks.push_back (
        { .kind = Mark::Kind::Camp,
          .position =
            on_map (camp.hung ? hammock_middle (camp.hammock) : camp.hearth),
          .colour = DisplayColor (0.80f, 0.38f, 0.08f),
          .name = "camp",
          .keep_bearing = true });
    if (w.sauna)
      marks.push_back ({ .kind = Mark::Kind::Sauna,
                         .position = on_map (w.sauna->at),
                         .colour = DisplayColor (.54f, .16f, .069f),
                         .name = "Sauna",
                         .max_span = 3600.f * u::m });
    // Stop symbols come last, underneath the vehicles and place names.
    const auto now = bus_time (logic);
    w.bus.each_bus (now, [&] (std::size_t, const BusPose& bus) {
      marks.push_back ({ .kind = Mark::Kind::Bus,
                         .position = on_map (bus.position),
                         .heading = bus.forward,
                         .colour = DisplayColor (0.66f, 0.09f, 0.07f),
                         .name = "bus" });
    });
    using Place = terrain::RoadPlace::Kind;
    if (w.rider_home)
      marks.push_back ({ .kind = Mark::Kind::Place,
                         .position = on_map (at_height (*w.rider_home, {})),
                         .colour = place_kind (Place::Trailhead).ink,
                         .name = "Home",
                         .max_span = 600.f * u::m });
    marks.push_back ({ .kind = Mark::Kind::Place,
                       .position = on_map (w.home_base),
                       .colour = place_kind (Place::Trailhead).ink,
                       .name = "trailhead",
                       .keep_bearing = true });
    if (const auto& yard = w.places.boatyard; yard && w.around.pier) {
      const auto shore = [&] (const Jetty& j, const char* name) {
        marks.push_back ({ .kind = Mark::Kind::Place,
                           .position = on_map (j.root),
                           .colour = place_kind (Place::Landing).ink,
                           .name = name,
                           .place = Place::Landing,
                           .max_span = 6500.f * u::m });
      };
      shore (yard->jetty, "Båtvarv");
      shore (*w.around.pier, "Viken");
    }
    if (w.places.market) {
      const auto& day = *w.places.market;
      const auto place = trade_here (w);
      const auto* visit = place.trail;
      const auto site = [&] (position_t p, const char* name, bool chosen) {
        marks.push_back ({ .kind = Mark::Kind::Place,
                           .position = on_map (p),
                           .colour = DisplayColor (.77f, .165f, .064f),
                           .name = name,
                           .max_span = (chosen ? 6500.f : 2250.f) * u::m,
                           .keep_bearing = chosen });
      };
      // Keep the invitations in the index, off the ink of the local
      // lane. Searching for supper points at the parcel in town.
      if (map.search)
        for (const auto& v : day.visits)
          site (v.at, v.label.c_str (), false);
      // Every pickup stop can be found by name in the whole atlas.
      // Keep the seat and the passenger door distinct on local paper.
      for (const auto& job : day.hauls) {
        const auto& run = day.traffic.runs[job.run];
        const auto t = market::phase (now);
        const auto leg = job.leg (run, t);
        for (const auto* stop : { &job.load, &job.unload }) {
          const bool chosen =
            place.service == &job &&
            ((place.aboard && stop == &leg.to) ||
             (!place.aboard && stop == &leg.from && t < leg.depart &&
              (!visit || place.after_supper)));
          const auto p = market::door (stop->parking.frame);
          marks.push_back ({ .kind = Mark::Kind::Place,
                             .position = on_map (at_height (p, {})),
                             .colour = DisplayColor (.57f, .205f, .056f),
                             .name = stop->ticket.c_str (),
                             .max_span = (chosen ? 42000.f : 640.f) * u::m,
                             .keep_bearing = chosen });
        }
        if (!place.aboard && t > leg.depart && t < leg.arrive) {
          const auto moving = job.at (run, t);
          marks.push_back (
            { .kind = Mark::Kind::Jeep,
              .position = on_map (at_height (moving.frame.at, {})),
              .colour = DisplayColor (.04f, .20f, .48f),
              .name = "Market pickup",
              .max_span = 6200.f * u::m });
        }
      }
      for (const auto& h : day.halls)
        site (h.table (), h.label.c_str (), false);
      for (const auto& e : day.errands)
        if (place.hall == e.hall && !e.walk.points.empty () && !visit) {
          const bool fish = e.goods == market::Goods::herring;
          marks.push_back (
            { .kind = Mark::Kind::Place,
              .position = on_map (at_height (e.walk.points.front (), {})),
              .colour = fish ? DisplayColor (.04f, .27f, .51f)
                             : DisplayColor (.065f, .33f, .17f),
              .name = fish ? "Herring" : "Greens",
              .max_span = 750.f * u::m });
        }
      for (const auto& p : w.places.market->suppers)
        if (p.cupboard)
          site (p.cupboard->shelf.at, "Wayside cupboard", false);
      if (visit && !place.after_supper) {
        site (visit->fire.at, "Supper", true);
        // Keep the direction as well as the distance. The arrow
        // turns with the person who took the parcel, and disappears
        // when there is nobody on the road.
        if (auto host = market::wayfarer (*visit, logic.m_hospitality, now))
          marks.push_back ({ .kind = Mark::Kind::Companion,
                             .position = on_map (at_height (host->at, {})),
                             .heading = host->heading,
                             .colour = DisplayColor (.54f, .056f, .197f),
                             .name = "Keeper",
                             .max_span = 6500.f * u::m });
      }
      if (const auto* pair = lane_here (w)) {
        const auto here = [&] (position_t p, const char* name) {
          marks.push_back ({ .kind = Mark::Kind::Place,
                             .position = on_map (p),
                             .colour = DisplayColor (.055f, .31f, .17f),
                             .name = name,
                             .max_span = 975.f * u::m });
        };
        here (pair->gate.at, "Garden gate");
        here (pair->door.at, "Kitchen");
        if (pair->bench)
          here (pair->bench->at,
                pair->roof ? "Sheltered seat" : "Wayside seat");
        const auto t = market::phase (now);
        for (auto gift : { market::Gift::flowers, market::Gift::bread })
          if (auto hand = market::passing_basket (*pair, gift, t)) {
            const bool flowers = gift == market::Gift::flowers;
            marks.push_back ({ .kind = Mark::Kind::Companion,
                               .position = on_map (hand->at),
                               .heading = hand->forward,
                               .colour = flowers
                                           ? DisplayColor (.48f, .09f, .39f)
                                           : DisplayColor (.62f, .27f, .037f),
                               .name = flowers ? "Flowers" : "Bread",
                               .max_span = 975.f * u::m,
                               .in_transit = true });
          }
      }
    }
    if (skating_lake)
      marks.push_back ({ .kind = Mark::Kind::Place,
                         .position = on_map (*skating_lake),
                         .colour = DisplayColor (.12f, .52f, .73f),
                         .name = "Ice skating lake" });
    if (ski_run)
      marks.push_back ({ .kind = Mark::Kind::Place,
                         .position = on_map (ski_run->start),
                         .colour = DisplayColor (.18f, .43f, .68f),
                         .name = "Ski run" });
    if (w.base) {
      if (w.base->runway.valid) {
        const position_t mid =
          w.base->runway.start +
          quantity_cast<isq::position_vector> (
            along (w.base->runway.forward, 0.5f * w.base->runway.length));
        marks.push_back ({ .kind = Mark::Kind::Place,
                           .position = on_map (mid),
                           .colour = DisplayColor (0.28f, 0.44f, 0.56f),
                           .name = "airfield" });
      }
      if (w.base->launch_site.valid)
        marks.push_back ({ .kind = Mark::Kind::Place,
                           .position = on_map (w.base->launch_site.at),
                           .colour = DisplayColor (0.94f, 0.56f, 0.16f),
                           .name = "launch site" });
      if (w.base->nasa_site.valid)
        marks.push_back ({ .kind = Mark::Kind::Place,
                           .position = on_map (w.base->nasa_site.at),
                           .colour = DisplayColor (0.10f, 0.34f, 0.78f),
                           .name = "NASA LC-39A" });
    }
    marks.insert (
      marks.end (), m_legend.places.begin (), m_legend.places.end ());
    for (const auto* line : { w.around.rail, w.around.ferry }) {
      if (!line)
        continue;
      const auto colour = line->ferry () ? DisplayColor (0.03f, 0.35f, 0.56f)
                                         : DisplayColor (0.84f, 0.15f, 0.10f);
      for (const auto& stop : line->stops ())
        marks.push_back ({ .kind = Mark::Kind::Station,
                           .position = stop.sign,
                           .heading = stop.forward,
                           .colour = colour,
                           .name = stop.name.c_str () });
      line->each_bus (now, [&] (std::size_t, const BusPose& vehicle) {
        marks.push_back (
          { .kind = Mark::Kind::Bus,
            .position = on_map (vehicle.position),
            .heading = vehicle.forward,
            .colour = colour,
            .name = line->ferry () ? "Passenger ferry" : "train" });
      });
    }
    marks.insert (marks.end (), m_legend.stops.begin (), m_legend.stops.end ());
    return marks;
  }

  void HeadsUp::forget_map () {
    downhill = {};
    // On desktop, releasing the future joins before its borrows expire.
    m_local_paint = {};
#ifndef __EMSCRIPTEN__
    m_paint_span = 0.0f * u::m;
#endif
    m_atlas_ink = {};
    m_curve_bounds = {};
    m_legend = {};
    m_pen = {};
    m_map_structures = {};
    navigator = {};
    map.forget ();
  }

  void HeadsUp::update_local_map (render::Renderer& r,
                                  const HudWorld& w,
                                  plan_position_t subject) {
    if (!map.painted ())
      return;
    const plan_extent_t period = map.period ();
    const meters_t period_x = plan_value (period).x () * u::m;
    const meters_t period_z = plan_value (period).z () * u::m;
    if (period_x <= 0.0f * u::m || period_z <= 0.0f * u::m)
      return;
    auto [focus_center, focus_span] = map.active_region (subject);
    if (map.expanded () && navigator.bounds ().width () > points_t {}) {
      focus_center = navigator.view ().center;
      focus_span = 2.f * navigator.view ().reach ();
    }
#ifndef __EMSCRIPTEN__
    // Only one painter at a time. Drain it even if the player has since
    // zoomed out to the base sheet, but never upload an obsolete picture.
    std::optional<MapSheet::LocalPicture> finished;
    if (m_local_paint.valid ()) {
      if (m_local_paint.wait_for (std::chrono::seconds (0)) !=
          std::future_status::ready)
        return;
      finished = m_local_paint.get ();
    }
#endif
    constexpr meters_t large_world_threshold = 15000.0f * u::m;
    const bool zoomed_open = (map.open () || map.expanded ()) &&
                             focus_span < 0.75f * std::min (period_x, period_z);
    if (std::max (period_x, period_z) <= large_world_threshold &&
        !zoomed_open) {
#ifdef __EMSCRIPTEN__
      m_local_paint.reset ();
#endif
      return;
    }

    // Both the painter and draw_ground must account for the longer
    // reach of the far corners when the survey plane is inclined.
    constexpr auto max_span = 5600.f * u::m;
    const auto needed =
      map.open () ? 2.f * MapSheet::atlas_reach (focus_span) : focus_span;
    if (needed <= meters_t {} || needed > max_span)
      return;
    const auto target = map.open ()
                          ? std::max (1.86f * focus_span, 1.18f * needed)
                          : 1.55f * focus_span;
    const auto local_span =
      std::clamp (target, (map.open () ? 520.f : 1600.f) * u::m, max_span);
    const auto covers = [&] (plan_position_t center, meters_t span) {
      if (span < std::min (1.04f * needed, max_span) ||
          span > 1.85f * local_span)
        return false;
      const auto d = terrain::torus_offset (center, focus_center, period);
      const auto margin = std::min (.14f * local_span, .5f * (span - needed));
      return std::max (abs (x_of (d)), abs (z_of (d))) <= margin;
    };
#ifndef __EMSCRIPTEN__
    if (finished && covers (m_paint_center, m_paint_span)) {
      map.set_local (r, std::move (*finished), m_paint_center, m_paint_span);
      return;
    }
#endif
    if (map.local_picture () &&
        covers (map.local_center (), map.local_span ())) {
#ifdef __EMSCRIPTEN__
      m_local_paint.reset ();
#endif
      return;
    }

    MOPPE_PROFILE_ZONE ("hud.update_local_map");
    const auto* fine = mov::attached_refinement (w.world.surface ());
    const auto highest = map.highest_above_sea ();
    const auto paint =
      [&world = w.world] (RegionalRelief& region,
                          int rows) -> std::optional<MapSheet::LocalPicture> {
      const auto forest = [&world] (plan_position_t at) {
        return world.reading<map::forest_cover> (at_height (at, 0.0f * u::m));
      };
      // Live ecological readings from resident PlayFields so zoomed sheets in
      // 80x80 km worlds carry the same birch, spruce, bog, heather, lichen,
      // pasture, and snowfield richness as the whole-world sheet.
      const MapEcologySampler ecology = [&world] (plan_position_t at) {
        const position_t p = at_height (at, 0.0f * u::m);
        const auto share_of = [] (auto q) {
          return q.numerical_value_in (one) * proportion[one];
        };
        return MapEcologySample {
          .forest = world.reading<map::forest_cover> (p),
          .spruce = share_of (world.reading<map::spruce_abundance> (p)),
          .pine = share_of (world.reading<map::pine_abundance> (p)),
          .birch = share_of (world.reading<map::birch_abundance> (p)),
          .fell_birch =
            share_of (world.reading<map::mountain_birch_abundance> (p)),
          .dwarf_birch =
            share_of (world.reading<map::dwarf_birch_abundance> (p)),
          .sphagnum = share_of (world.reading<map::sphagnum_abundance> (p)),
          .lichen = share_of (world.reading<map::lichen_abundance> (p)),
          .grazing = share_of (world.reading<map::grazing_pressure> (p)),
          .erosion = share_of (world.reading<map::erosion_exposure> (p)),
          .wetness = share_of (world.reading<map::surface_moisture> (p)),
          .snow_support = share_of (world.reading<map::snow_support> (p)),
          .burn = share_of (world.reading<map::burn_recency> (p)),
        };
      };
      // Pure luminous relief & water base: contours, rivers, roads, trails,
      // and grid are rendered analytically on the GPU at Retina sharpness.
      const ReliefMapOptions local_opts {
        .include_vectors = false,
        .include_contours = false,
        .include_grid = false,
      };
      auto sheet = region.paint_rows (
        rows,
        world.surface (),
        forest,
        world.water_view (),
        world.rivers (),
        world.trails (),
        world.roads (),
        terrain::surface_elevation_point (world.params ().water_level),
        nullptr,
        local_opts,
        &ecology);
      if (!sheet)
        return std::nullopt;
      auto mips =
        render::build_rgba_mips (sheet->size, sheet->size, sheet->rgba, true);
      return MapSheet::LocalPicture { std::move (*sheet), std::move (mips) };
    };
#ifdef __EMSCRIPTEN__
    // Keep the whole-world survey and live vector layers on screen
    // while drawing a finer sheet. Discard work when its view moves away.
    constexpr int local_size = 512;
    if (local_span * float (map.picture ()->width) >=
        std::min (period_x, period_z) * float (local_size)) {
      m_local_paint.reset ();
      return;
    }
    if (!m_local_paint ||
        !covers (m_local_paint->center (), m_local_paint->span ()))
      m_local_paint.emplace (
        focus_center, local_span, local_size, highest, fine);
    if (auto picture = paint (*m_local_paint, 12)) {
      map.set_local (r,
                     std::move (*picture),
                     m_local_paint->center (),
                     m_local_paint->span ());
      m_local_paint.reset ();
    }
#else
    m_paint_center = focus_center;
    m_paint_span = local_span;
    m_local_paint = std::async (std::launch::async, [=] {
      constexpr int local_size = 1024;
      RegionalRelief region (
        focus_center, local_span, local_size, highest, fine);
      return paint (region, local_size).value ();
    });
#endif
  }

  void HeadsUp::add_chart (HudState& state,
                           const FrameView& frame,
                           std::span<const MapSheet::Mark> marks) const {
    if (!map.picture ())
      return;
    HudState::Chart& chart = state.chart;
    chart.picture = map.picture ();
    chart.local_picture = map.local_picture ();
    chart.local_center = map.local_center ();
    chart.local_span = map.local_span ();
    chart.period = map.period ();
    chart.subject = plan (frame.hud.subject_position);
    // Ahead is where the camera looks; looking down or up, its top
    // (or its foot) leans the way it faces. Not yet a unit vector: the
    // HUD makes it one.
    const direction_t& forward = frame.camera.forward;
    const direction_t& up = frame.camera.up;
    const direction_t axis =
      direction_value (forward)[1] < 0.0f ? forward + up : forward - up;
    chart.ahead = plan_unit_direction (plan (direction_value (axis)));
    chart.facing =
      plan_unit_direction (plan (direction_value (frame.hud.subject_heading)));
    chart.daylight = frame.lighting.daylight;
    using Kind = MapSheet::Mark::Kind;
    using Pin = HudState::Chart::Pin;
    for (const MapSheet::Mark& mark : marks) {
      if (mark.kind == Kind::Walker || mark.at_depot ||
          chart.pin_count >= static_cast<int> (chart.pins.size ()))
        continue;
      Pin& pin = chart.pins[chart.pin_count++];
      pin.kind = mark.kind == Kind::Companion  ? Pin::Kind::Companion
                 : mark.kind == Kind::Waypoint ? Pin::Kind::Camp
                 : mark.kind == Kind::Bike     ? Pin::Kind::Bike
                 : mark.kind == Kind::Camp || mark.kind == Kind::Wildfire
                   ? Pin::Kind::Camp
                 : mark.kind == Kind::Sauna  ? Pin::Kind::Sauna
                 : mark.kind == Kind::Music  ? Pin::Kind::Music
                 : mark.kind == Kind::Garden ? Pin::Kind::Garden
                 : mark.kind == Kind::Place  ? Pin::Kind::Place
                 : mark.kind == Kind::Bus    ? Pin::Kind::Bus
                 : mark.kind == Kind::BusStop || mark.kind == Kind::Station
                   ? Pin::Kind::BusStop
                   : Pin::Kind::Machine;
      pin.place = mark.place;
      pin.position = terrain::plan (mark.position);
      pin.colour = mark.colour;
      pin.keep_bearing = mark.keep_bearing;
    }
  }

  void HeadsUp::draw_map (render::Renderer& r,
                          const HudWorld& w,
                          std::span<const MapSheet::Mark> marks,
                          int width_pts,
                          int height_pts) {
    if (!map.painted ())
      return;
    dl.clear ();
    text.clear ();
    curves.clear ();
    const platform::Insets safe_insets = platform::safe_insets ();
    const float safe_x = safe_insets.left.numerical_value_in (display_point);
    const float safe_y = safe_insets.top.numerical_value_in (display_point);
    dl.translate (safe_x, safe_y, 0);
    const points_t width = static_cast<float> (width_pts) * u::pt;
    const points_t height = static_cast<float> (height_pts) * u::pt;
    map.prepare_relief (w.world.surface (),
                        w.world.water_view (),
                        w.ground.world.water_level,
                        plan (w.session.subject_position ()));
    const auto view = map.draw_base (dl, marks, width, height);
    if (!view)
      return;
    std::optional<MapSheet::Hover> hover;
    if (map_pointer) {
      const points_t hx = map_pointer->first - safe_insets.left;
      const points_t hy = map_pointer->second - safe_insets.top;
      if (auto picked =
            map.pick (hx, hy, width, height, w.session.subject_position ())) {
        // Read the bounds painted for the previous input frame, just
        // as a click does. Name, elevation and distance all refer to
        // the place, even at the far end of its printed name.
        const char* nearest_name = nullptr;
        if (const auto* label = navigator.targets.find (hx, hy)) {
          *picked = label->at.point_for (
            terrain::world_plan_origin, *picked, map.period ());
          nearest_name = label->name.c_str ();
        } else {
          // A moving bus or a parked bike can have a useful name with
          // no label. Measure the radius on the inclined map itself.
          auto best = 6.f * u::pt;
          for (const auto& m : marks) {
            if (!m.name || !*m.name)
              continue;
            const auto place = terrain::plan (m.position)
                                 .point_for (terrain::world_plan_origin,
                                             view->center,
                                             view->period);
            const auto symbol = view->project (place);
            const auto d = hypot (hx - symbol.x, hy - symbol.y);
            if (d < best) {
              best = d;
              nearest_name = m.name;
            }
          }
        }
        const meters_t ground_y =
          terrain::surface_elevation_value (w.ground.elevation (*picked)) *
          u::m;
        const meters_t water_y =
          terrain::surface_elevation_value (w.ground.still_water (*picked)) *
          u::m;
        const meters_t sea_y = w.ground.world.water_level;
        const bool frozen = w.ground.frozen_water (*picked);
        const meters_t depth = water_y - ground_y;
        const bool open_water = depth > 0.35f * u::m && !frozen;
        const int above_sea = static_cast<int> (
          std::lround (meters_value (std::max (ground_y, water_y) - sea_y)));
        const int depth_m =
          std::max (1, static_cast<int> (std::lround (meters_value (depth))));

        // Grid coordinates in kilometres modulo world period.
        const meters_t px_m = plan_value (map.period ()).x () * u::m;
        const meters_t pz_m = plan_value (map.period ()).z () * u::m;
        const auto wrap_km = [] (meters_t v, meters_t p) -> meters_t {
          if (p <= 0.0f * u::m)
            return 0.0f * u::m;
          return terrain::wrap_coordinate (v, p);
        };
        char coord_buf[64];
        std::snprintf (
          coord_buf,
          sizeof coord_buf,
          "E %.2f  N %.2f",
          wrap_km (x_of (*picked), px_m).numerical_value_in (u::km),
          wrap_km (z_of (*picked), pz_m).numerical_value_in (u::km));

        // Distance & 8-wind compass bearing from the player.
        const plan_displacement_t rel = terrain::torus_offset (
          plan (w.session.subject_position ()), *picked, map.period ());
        const meters_t dist = length (rel);
        std::string dist_str;
        if (dist >= 15.0f * u::m) {
          static constexpr const char* winds[8] = { "N", "NE", "E", "SE",
                                                    "S", "SW", "W", "NW" };
          const radians_t ang = libm::atan2 (x_of (rel), -z_of (rel));
          const int sector =
            static_cast<int> (std::floor (
              (radians_value (ang) / (2.0f * std::numbers::pi_v<float>)+1.0f +
               0.0625f) *
              8.0f)) &
            7;
          char dbuf[48];
          const long rounded_m = std::lround (meters_value (dist));
          if (rounded_m >= 1000)
            std::snprintf (dbuf,
                           sizeof dbuf,
                           "%.1f km %s",
                           meters_value (dist) / 1000.0f,
                           winds[sector]);
          else
            std::snprintf (
              dbuf, sizeof dbuf, "%ld m %s", rounded_m, winds[sector]);
          dist_str = dbuf;
        }

        std::string elev =
          open_water
            ? "water " + std::to_string (depth_m) + " m deep"
            : (frozen ? "ice " : "") + std::to_string (above_sea) + " m";
        std::string note = nearest_name
                             ? std::string (nearest_name) + "  \u00b7  " + elev
                             : std::string (coord_buf) + "  \u00b7  " + elev;
        if (!dist_str.empty ())
          note += "  \u00b7  " + dist_str;
        hover = MapSheet::Hover { .x = hx, .y = hy, .note = std::move (note) };
      }
    }

    // The survey's one-metre slabs stop at the physical road edge.
    // The printed casing is wider. Lay the town wash under that ink.
    {
      const render::ui::Overlay overlay (dl);
      map_vec::draw_paving (dl, *view, m_map_structures);
    }
    r.draw_hud (dl);
    dl.clear ();
    dl.translate (safe_x, safe_y, 0);

    // Stage 2: Analytic GPU quadratic Bézier contours, grid, rivers, roads,
    // footpaths, dashed trail, and sanctuary sightlines.
    auto& ink = m_atlas_ink;
    // Wider sheets have no contours and do not depend on terrain streaming.
    const auto* fine = view->span_x <= MapContourCache::max_span
                         ? mov::attached_refinement (w.world.surface ())
                         : nullptr;
    const auto revision =
      fine ? std::optional (fine->revision ()) : std::nullopt;
    if (!ink.camera || !ink.camera->same_projection (*view) ||
        ink.refinement != revision) {
      ink.curves.clear ();
      ink.labels.clear ();
      ink.contours.emit (
        ink.curves,
        ink.labels,
        *view,
        w.world.surface (),
        w.world.water_view (),
        terrain::surface_elevation_point (w.world.params ().water_level),
        map.highest_above_sea (),
        fine);
      m_pen.networks (ink.curves,
                      *view,
                      w.world.rivers (),
                      w.world.trails (),
                      w.world.roads (),
                      true,
                      true,
                      m_curve_bounds);
      ink.camera = *view;
      ink.refinement = revision;
    }
    curves.append (ink.curves);
    if (const auto& yard = w.places.boatyard)
      m_pen.waterway (curves, *view, yard->crossing.points);
    footways (w, m_pen, curves, *view);
    const auto route = navigator.draft && navigator.draft->vehicle
                         ? navigator.draft->plan.route
                         : map.route ();
    if (route)
      m_pen.route (curves, *view, *route);
    curves.translate (safe_x, safe_y);
    r.draw_hud_curves (curves);

    // Stage 3: Crisp scale-true structures, sanctuaries, neatline border,
    // summits, contour figures, symbols, labels, footer, and compass rose.
    {
      const render::ui::Overlay overlay (dl);
      draw_map_structures (dl,
                           *view,
                           &m_map_structures,
                           w.world.roads (),
                           &w.world.route_graph ());
      map.draw_overlay (dl,
                        text,
                        hud.font (),
                        marks,
                        ink.labels,
                        wheel.placing
                          ? std::string ("Place: ") +
                              ActionWheel::site_action (*wheel.placing).name ()
                          : "MOPPE  \u00b7  SEED " +
                              std::to_string (w.world.recipe ().seed ().value),
                        width,
                        height,
                        hover,
                        &navigator.targets,
                        wheel.placing.has_value ());
    }
    if (hud.font ()) {
      // The HUD composites its text after all triangles. Complete the
      // paper first so names cannot appear through the controls.
      text.translate (safe_x, safe_y);
      r.draw_hud_text (text);
      r.draw_hud (dl);
      dl.clear ();
      dl.translate (safe_x, safe_y, 0);
      text.clear ();
      if (wheel.placing) {
        if (hover)
          hud.draw_shaded (text,
                           hover->x,
                           hover->y + 7.f * u::pt,
                           "+",
                           { .size = 28.f },
                           render::TextAlign::Center);
        return;
      }
      navigator.atlas (dl,
                       text,
                       map.names (*hud.font ()),
                       *view,
                       plan (w.session.subject_position ()),
                       map.search.has_value ());
    }
  }

  Hud::MultiplayerView HeadsUp::multiplayer_view (const HudWorld& w) const {
    Hud::MultiplayerView view;
    view.active = w.company.link != nullptr;
    view.editing = multiplayer_editing;
    view.pad = using_gamepad;
    view.chosen = multiplayer_selection.row (w.company.snapshots ());
    view.on_foot = w.session.logic ().m_doing == Doing::on_foot () &&
                   !w.session.logic ().m_on_moon;
    view.input = multiplayer_input;
    const DisplayColor pale (0.85f, 0.85f, 0.85f);
    view.self_jacket = figure::jacket_colour (w.company.outfit, pale);
    view.self_name = outfit_name (w.company.outfit);

    const terrain::WorldRecipe& recipe = w.world.recipe ();
    char world_buf[96];
    std::snprintf (world_buf,
                   sizeof world_buf,
                   "Seed %u  \u00b7  %d samples  \u00b7  %.1f km",
                   static_cast<unsigned> (recipe.seed ().value),
                   recipe.resolution (),
                   extent_value (recipe.extent ())[0] / 1000.0f);
    view.world_line = world_buf;

    if (!w.company.link) {
      view.status_line = "Offline";
    } else {
      view.status_line = w.company.link->transport_description ();
      if (!w.company.link->ready ())
        view.status_line += "  (connecting...)";
    }

    if (!w.company.last_error.empty ())
      view.error_line = w.company.last_error;
    else if (w.company.link && !w.company.link->last_error ().empty ())
      view.error_line = w.company.link->last_error ();
    else if (w.company.elsewhere && !w.company.elsewhere_note.empty ())
      view.error_line = w.company.elsewhere_note;

    for (const RemotePeer& peer : w.company.peers) {
      if (!peer.snapshot)
        continue;
      const auto& guest = *peer.snapshot;
      Hud::MultiplayerView::PeerLine line;
      line.jacket = figure::jacket_colour (peer.outfit, pale);
      line.name = outfit_name (peer.outfit);
      line.activity = travel_label (guest.mode);
      if (guest.lying_down () || guest.place_rest_load > .5f * proportion[one])
        line.activity = "Resting";
      else if (guest.walker && guest.walker->runners.equipped ())
        line.activity =
          guest.walker->runners.skiing () ? "Skiing" : "Ice skating";
      else if (guest.walker && guest.walker->swimming)
        line.activity = "Swimming";
      else if ((guest.walker && guest.walker->rod) || guest.helm_rod)
        line.activity = "Fishing";
      else if (guest.walker && guest.pan_on &&
               length (plan (guest.walker->position) - plan (guest.pan_place)) <
                 pan_reach)
        line.activity = "Cooking";
      if (const auto vehicle = driven_machine (guest.mode))
        line.ride = view.on_foot &&
                    seat_available (guest, *vehicle, w.company.snapshots ());
      if (auto location = w.company.locate (w.session, guest)) {
        const auto range =
          length (terrain::torus_offset (plan (w.session.subject_position ()),
                                         plan (location->position),
                                         w.ground.period ()));
        char distance[32];
        if (range < 1000.f * u::m)
          std::snprintf (
            distance, sizeof distance, "%.0f m", meters_value (range));
        else
          std::snprintf (distance,
                         sizeof distance,
                         "%.1f km",
                         range.numerical_value_in (u::km));
        line.distance = distance;
      }
      line.delay_ms = static_cast<int> (std::lround (
        peer.track.delay ().numerical_value_in (mp_units::si::second) *
        1000.0));
      view.peers.push_back (std::move (line));
    }
    return view;
  }

  void HeadsUp::add_bus_board (HudState& state,
                               const HudWorld& w,
                               const FrameView& frame,
                               points_t width,
                               points_t height) {
    constexpr meters_t shown_within = 40.0f * u::m;
    constexpr meters_t faded_within = 25.0f * u::m;
    if (!hud.font () || map.open () || (w.phone && w.phone->visible ()))
      return;
    const auto on_foot = w.session.logic ().m_doing == Doing::on_foot ();
    // Keep the timetable readable for someone coming to a stop. A
    // passing motorist has the shelter, the sign and the map symbol.
    const auto reading =
      on_foot ? 1.f
              : 1.f - band (1.f * u::m / u::s,
                            5.f * u::m / u::s,
                            speed_t (w.session.subject_speed_kmh ()))
                        .numerical_value_in (one);
    if (reading <= 0.f)
      return;
    const position_t subject = w.session.subject_position ();
    const plan_extent_t& period = w.places.period;
    const auto* rail = w.around.rail;
    const auto* ferry = w.around.ferry;
    if (w.session.logic ().m_doing.on_transit ())
      return;
    const auto& line =
      ferry && bus_stop_near (*ferry, subject, shown_within, period) ? *ferry
      : rail && bus_stop_near (*rail, subject, shown_within, period) ? *rail
                                                                     : w.bus;
    const auto stop = bus_stop_near (line, subject, shown_within, period);
    if (!stop)
      return;
    const BusStop& at = line.stops ()[*stop];
    const position_t sign =
      at.sign.point_for (terrain::world_origin, subject, period);
    const meters_t off = at.distance_to (subject, period);
    const opacity_t shown =
      std::clamp ((shown_within - off) / (shown_within - faded_within),
                  0.0f * one,
                  1.0f * one)
        .numerical_value_in (one) *
      opacity[one];
    // Its foot over the bus's roof and the luggage on its rack, where
    // the camera sees it: the projection's local arithmetic, in metres.
    const FrameCamera& camera = frame.camera;
    const position_t foot =
      sign + quantity_cast<isq::position_vector> (
               displacement (0.0f * u::m, 3.4f * u::m, 0.0f * u::m));
    const displacement_t to =
      quantity_cast<isq::displacement> (foot - camera.position);
    // At the lift the sign is directly overhead, outside first-person view.
    points_t x = 0.5f * width, y = 0.16f * height;
    if ((!line.railway () && !line.ferry ()) || off >= 4.5f * u::m ||
        w.session.logic ().m_doing != Doing::on_foot ()) {
      const meters_t ahead =
        dot (displacement_value (to), direction_value (camera.frame_forward)) *
        u::m;
      if (ahead < 0.5f * u::m || shown <= 0.0f * opacity[one])
        return;
      const scale_factor_t half =
        tan (0.5f * camera.field_of_view) * scale_factor[one];
      const meters_t frustum_y = ahead * half.numerical_value_in (one);
      const meters_t frustum_x =
        frustum_y * camera.aspect.numerical_value_in (one);
      if (frustum_x <= 1e-4f * u::m || frustum_y <= 1e-4f * u::m)
        return;
      const meters_t across =
        dot (displacement_value (to), direction_value (camera.right)) * u::m;
      const meters_t above =
        dot (displacement_value (to), direction_value (camera.up)) * u::m;
      x = (0.5f + 0.5f * (across / frustum_x).numerical_value_in (one)) * width;
      y = (0.5f - 0.5f * (above / frustum_y).numerical_value_in (one)) * height;
    }
    const std::string due = bus_due_words (
      line.passenger_due (*stop, w.session.logic (), w.around.day_pace),
      line.ferry ()     ? "Ferry"
      : line.railway () ? "Train"
                        : "Bus");
    const auto edge = std::min ({ x, width - x, y, height - y });
    const auto clear = band (0.f * u::pt, 24.f * u::pt, edge);
    const auto note =
      hud.callout (x, y, width, height, at.name, due, false, state.caption_top);
    const auto alpha = shown * (reading * clear.numerical_value_in (one));
    if (alpha > .1f * opacity[one]) {
      state.timetable = note.label;
      // The stop often carries the name of the very village we are
      // approaching. Give its place marker to the timetable.
      for (int i = 0; i < state.waymark_count; ++i) {
        auto& mark = state.waymarks[i];
        if (mark.who == HudState::Waymark::Place && mark.name == at.name)
          mark.alpha *= 1.f - opacity_value (alpha);
      }
    }
    hud.draw_callout (curves,
                      text,
                      note,
                      at.name,
                      due,
                      { DisplayColor (1.f, .84f, .34f), alpha });
  }

  std::optional<Hud::PromptHit> HeadsUp::prompt_hit (
    std::optional<std::pair<points_t, points_t>> pointer) const {
    const auto inset = platform::safe_insets ();
    auto hit = pointer ? hud.prompt_hit (pointer->first - inset.left,
                                         pointer->second - inset.top)
                       : hud.prompt_hit ();
    if (!hit || hud.hidden ())
      return {};
    hit->box = hit->box.translated (inset.left, inset.top);
    return hit;
  }

  bool HeadsUp::on_chart (points_t x, points_t y) const {
    if (!hud.hidden () && !map.open ()) {
      const auto safe = platform::safe_insets ();
      if (navigator.hit (x - safe.left, y - safe.top) !=
          Navigator::Hit::outside)
        return true;
    }
    const auto& chart = hud.last_chart_view ();
    if (!chart || hud.hidden () || map.open ())
      return false;
    const auto inset = platform::safe_insets ();
    return chart->within_chart (x - inset.left, y - inset.top);
  }

  void HeadsUp::draw (render::Renderer& r,
                      const HudWorld& w,
                      const OpeningDirector& opening,
                      const FrameView& frame) {
    const FrameVisibility& visibility = frame.visibility;

    hud.reset_prompt_hit ();
    adventure_button.reset ();
    // HUD, kept inside the safe area (notch / home indicator).
    dl.clear ();
    text.clear ();
    const platform::Insets safe_insets = platform::safe_insets ();
    const auto in_points = [] (points_t length) {
      return length.numerical_value_in (display_point);
    };
    dl.translate (in_points (safe_insets.left), in_points (safe_insets.top), 0);
    const int hud_width =
      r.width_pts () - (int)in_points (safe_insets.left + safe_insets.right);
    const int hud_height =
      r.height_pts () - (int)in_points (safe_insets.top + safe_insets.bottom);
    const points_t width = static_cast<float> (hud_width) * u::pt;
    const points_t height = static_cast<float> (hud_height) * u::pt;
    if (const auto* peer = w.company.watched ()) {
      const auto i = peer - w.company.snapshots ().data ();
      const std::string label = std::string ("Watching ") +
                                outfit_name (w.company.active_outfits[i]) +
                                "   Cmd+X  Next    Esc  Return";
      if (const auto* font = hud.font ()) {
        const render::ui::Overlay overlay (dl);
        const auto size = std::min (16.f * u::pt, width / 25.f);
        const auto half =
          .5f * font->measure (label, { .size = points_value (size) }) * u::pt +
          size;
        const auto mid = width / 2.f;
        dl.color (.015f, .045f, .055f, .82f);
        render::ui::rounded (
          dl, { mid - half, size, mid + half, size * 3.2f }, size);
        font->draw (text,
                    points_value (mid),
                    points_value (size * 2.45f),
                    label,
                    { .size = points_value (size) },
                    render::TextAlign::Center);
        text.translate (in_points (safe_insets.left),
                        in_points (safe_insets.top));
        r.draw_hud_text (text);
        r.draw_hud (dl);
      }
      return;
    }
    if (gallery.active && !wheel.outings ()) {
      gallery.width = width;
      gallery.height = height;
      gallery.shields.clear ();
      gallery.friends.clear ();
      const pointing_detail::Lens lens (frame.camera, r);
      gallery.eye = frame.camera.position;
      gallery.right = lens.right;
      gallery.up = lens.up;
      gallery.ahead = lens.ahead;
      gallery.focal = lens.focal;
      gallery.principal = { lens.cx - safe_insets.left,
                            lens.cy - safe_insets.top };
      const auto period = w.ground.period ();
      gallery.near =
        length (terrain::torus_offset (
          plan (gallery.eye), plan (gallery.line), period)) < 60.f * u::m;
      for (int i = 0; i < 8; ++i) {
        const auto centre =
          terrain::nearest_image (gallery.props[i], gallery.eye, period);
        gallery.visible[i] = centre;
        gallery.clear[i] =
          gallery.near && !gallery.down[i] &&
          lens.project (centre).has_value () &&
          w.ground.trunks.cast_mover (
            gallery.eye, {}, {}, .02f * u::m, centre - gallery.eye) >=
            1.f * proportion[one];
        if (gallery.clear[i]) {
          // A rise in the ground can hide the range from a nearby trail.
          for (int step = 1; step < 12; ++step) {
            const auto at = pointing_detail::offset (
              gallery.eye, (centre - gallery.eye) * (step / 12.f));
            if (y_of (at) < y_of (w.ground.on_ground (plan (at)))) {
              gallery.clear[i] = false;
              break;
            }
          }
        }
      }
      const auto protect = [&] (position_t feet,
                                meters_t size,
                                meters_t limit,
                                std::uint64_t player = 0) {
        const auto at = terrain::nearest_image (
          feet, frame.camera.position, w.ground.period ());
        const auto body = pointing_detail::offset (
          at, displacement (0.f * u::m, size * .48f, 0.f * u::m));
        const meters_t distance =
          dot (displacement_value (body - frame.camera.position),
               direction_value (lens.ahead)) *
          u::m;
        if (distance > limit)
          return;
        if (const auto pt = lens.project (body)) {
          const auto x = pt->first - safe_insets.left;
          const auto y = pt->second - safe_insets.top;
          const auto radius = std::max (
            9.f * u::pt,
            lens.focal * scalar_value (size / std::max (.1f * u::m, distance)));
          if (x + radius >= points_t {} && x - radius <= width &&
              y + radius >= points_t {} && y - radius <= height) {
            if (player)
              gallery.friends.push_back ({ { x, y }, radius * .65f, player });
            else
              gallery.shields.push_back ({ { x, y }, radius });
          }
        }
      };
      for (const auto& animal : w.session.animals ().animals ())
        protect (animal.position, traits (animal.species).length, 450.f * u::m);
      for (const auto& bird : w.session.hens ().birds ())
        protect (bird.position, .55f * u::m, 90.f * u::m);
      for (const auto& guest : w.company.snapshots ())
        if (const auto at = w.company.locate (w.session, guest))
          protect (at->position,
                   guest.walker ? 1.65f * u::m : 2.5f * u::m,
                   450.f * u::m,
                   guest.player);
      draw_gallery (gallery, dl, text, hud.font ());
      text.translate (in_points (safe_insets.left),
                      in_points (safe_insets.top));
      r.draw_hud_text (text);
      r.draw_hud (dl);
      return;
    }
    // An open menu must remain usable even during the bus flyover or
    // with scenery-only capture switches enabled.
    const auto& mode = w.session.logic ().m_doing;
    const bool driving = mode.way == Doing::Way::driving &&
                         machine_kind (mode.machine).medium != Medium::air;
    const auto reading = wheel.reading () && visibility.game_hud;
    const Navigator::Frame guide {
      .width = width,
      .height = height,
      .here = plan (frame.hud.subject_position),
      .ahead = plan_unit_direction (
        plan (direction_value (frame.hud.subject_heading))),
      .speed = w.session.subject_speed_kmh (),
      .dt = frame.hud.frame_time,
      .driving = driving,
      .expanded = map.expanded (),
      .touch = platform::touch_controls (),
      .diagnostics = hud.diagnostics (),
      .page = reading ? wheel.sheet () : nullptr,
      .choice = reading ? wheel.index () : 0,
      .ride = w.ride,
      .lead = w.lead,
      .ride_state = w.ride_state,
      .survey = &w
    };
    const auto& bath = w.session.logic ().m_sauna;
    const bool local = bath.view > .5f * proportion[one];
    // The west end of the porch sits under the small chart. Once on
    // the deck the player can still explicitly expand it with M.
    const bool on_deck =
      local && w.sauna &&
      z_of (w.sauna->local (w.session.walker ().position (),
                            w.ground.period ())) < sauna_layout::porch_front;
    const bool at_cabin = on_deck || bath.inside > .12f * proportion[one];
    const bool navigating =
      (!at_cabin || map.expanded ()) && visibility.game_hud && map.painted () &&
      !map.open () && !w.session.logic ().m_on_moon &&
      (!w.session.logic ().m_camp.resting || map.expanded ()) &&
      !multiplayer_open && !(w.terminal && w.terminal->open ()) &&
      !(w.customizer && w.customizer->open ()) && !w.air_mail_time &&
      (reading ||
       (!wheel.open () && !hud.hidden () && !(w.phone && w.phone->open ()))) &&
      navigator.frame (guide, map.period ());
    hud.reserve_chart ({});
    if (navigating) {
      hud.reserve_chart (navigator.bounds ());
    } else if (!map.open ())
      navigator.hide ();

    const auto draw_navigator = [&] (std::span<const MapSheet::Mark> marks) {
      if (!hud.font ())
        return;
      navigator.relief (w);
      navigator.backdrop (dl, map);
      const auto& view = navigator.view ();
      {
        const render::ui::Overlay overlay (dl);
        map_vec::draw_paving (dl, view, m_map_structures);
        map_vec::draw_sites (dl, view, m_map_structures);
      }
      r.draw_hud (dl);
      dl.clear ();
      dl.translate (
        in_points (safe_insets.left), in_points (safe_insets.top), 0);
      curves.clear ();
      m_pen.networks (curves,
                      view,
                      w.world.rivers (),
                      w.world.trails (),
                      w.world.roads (),
                      false,
                      false,
                      m_curve_bounds);
      if (const auto& yard = w.places.boatyard)
        m_pen.waterway (curves, view, yard->crossing.points);
      footways (w, m_pen, curves, view);
      navigator.ink (curves, map, guide, m_pen);
      curves.translate (in_points (safe_insets.left),
                        in_points (safe_insets.top));
      r.draw_hud_curves (curves);
      curves.clear ();
      navigator.overlay (dl, text, map.names (*hud.font ()), map, guide, marks);
    };
    if (wheel.placing) {
      draw_map (r, w, map_marks (w, {}), hud_width, hud_height);
      hud.offer ("Escape", "Cancel");
    } else if (wheel.menu_open () || (visibility.game_hud && wheel.open ())) {
      if (reading) {
        if (navigating)
          draw_navigator (map_marks (w, {}));
        curves.clear ();
        hud.draw_sheet (dl, text, curves, width, height, wheel);
      } else
        hud.draw_action_wheel (
          dl, text, width, height, wheel, w.company.link != nullptr);
      if (!wheel.reading () && wheel.page () != ActionWheel::guide) {
        // Activity wheels have no veil. Their illustrations go above
        // the dial, alongside the lettering.
        if (!dl.empty () &&
            (wheel.outings () || wheel.page () != ActionWheel::interact)) {
          r.draw_hud (dl);
          dl.clear ();
        }
        auto dial = wheel.layout (width, height);
        dial.x += safe_insets.left;
        dial.y += safe_insets.top;
        r.draw_hud_dial (dial);
      }
      // Fingers can choose wedges, rows and group tabs directly. Only
      // these nested wheels lack their own route to the previous page.
      if (wheel.page () == ActionWheel::world ||
          wheel.page () == ActionWheel::landscape)
        hud.offer ("Escape", "Back");
    } else if (visibility.cinematic_hud) {
      if (w.air_mail_time) {
        const auto t = seconds_value (*w.air_mail_time);
        const auto alpha =
          std::clamp (std::min (t, 3.0f - t) * 2.5f, 0.0f, 1.0f);
        if (alpha > 0.0f)
          hud.draw_shaded (
            text,
            width * 0.06f,
            height * 0.88f,
            "AIR MAIL",
            { .size = 32.0f, .alpha = alpha, .tracking = 0.22f });
        if (platform::touch_controls ())
          hud.offer ("Space", "Skip");
        else
          hud.draw_shaded (text,
                           width * 0.95f,
                           height * 0.94f,
                           "SPACE  SKIP",
                           { .size = 11.0f, .alpha = 0.72f, .tracking = 0.08f },
                           render::TextAlign::Right);
      }
      opening.draw_titles (hud, dl, text, hud_width, hud_height);
      // Only the opening is begun from; the way back (way_back.hh) ends
      // by itself.
      if (opening.active ())
        hud.draw_ride_prompt (
          text,
          frame.overlay.cinematic_prompt_alpha.numerical_value_in (one) *
            opacity[one],
          width,
          height);
    } else if (w.rescue_cutscene && w.rescue_cutscene->active ()) {
      w.rescue_cutscene->draw_overlay (hud, dl, text, width, height);
      hud.offer ("Space", "Skip");
    } else if (w.customizer && w.customizer->open () && w.customization &&
               (visibility.game_hud || w.customizer->snow_scene ())) {
      w.customizer->draw (hud, dl, text, width, height, *w.customization);
    } else if (visibility.game_hud && w.terminal && w.terminal->open ()) {
      w.terminal->draw (
        dl, text, hud.font (), width, height, w.terminal_context);
    } else if (visibility.game_hud && multiplayer_open) {
      hud.draw_multiplayer_menu (dl, text, width, height, multiplayer_view (w));
    } else if (visibility.game_hud && w.toboggan) {
      if (!hud.hidden ()) {
        hud.offer ("Space", "🛷");
        adventure_button =
          hud.draw_adventure_button (dl, text, width, false, true)
            .translated (safe_insets.left, safe_insets.top);
      }
    } else if (visibility.game_hud) {
      HudState hud_state = hud_state_for (frame.hud);
      hud_state.caption_top = w.caption_top;
      hud_state.pad_pointer = w.pad_pointer;
      add_basket_readings (hud_state, w);
      add_camp_readings (hud_state, w);
      add_fishing_readings (hud_state, w);
      add_prompt (hud_state, w);
      w.company.add_readings (hud_state, w.session);
      const auto& steps = w.session.logic ().m_hospitality.footsteps;
      if (steps.remaining > seconds_t {} && hud_state.notice_age > 6.f * u::s) {
        hud_state.notice_age = 6.42f * u::s - steps.remaining;
        hud_state.notice = steps.wet_notice
                             ? "The neighbours saw you sitting in the rain."
                           : steps.notice == market::Traces::Change::first
                             ? "One walk. Try the same way back."
                             : "Path remembered. Look here on your next visit.";
      }
      std::string race;
      if (downhill.phase != DownhillClock::Phase::Idle &&
          downhill.course < w.world.trails ().downhills.size () &&
          !map.open () && !w.session.logic ().m_on_moon) {
        hud_state.thumb_hint = hud_state.wheelie_hint = false;
        if (hud_state.notice_age > 6.f * u::s) {
          race =
            downhill.reading (w.world.trails ().downhills[downhill.course]);
          if (!race.empty ()) {
            hud_state.notice = race.c_str ();
            hud_state.notice_age = 1.f * u::s;
          }
        }
      }
      const bool on_moon = w.session.logic ().m_on_moon;
      const auto fires = frame.fires;
      if (!on_moon && !local) {
        add_waymarks (hud_state, w, frame, width, height, fires);
        curves.clear ();
        add_bus_board (hud_state, w, frame, width, height);
        if (downhill.echo != DownhillClock::Echo::Off && !hud.hidden () &&
            !map.open () && !(w.phone && w.phone->visible ()))
          echo_leaves (curves, downhill, width / 2.f);
        if (!curves.empty ()) {
          curves.translate (in_points (safe_insets.left),
                            in_points (safe_insets.top));
          r.draw_hud_curves (curves);
        }
      }
      if (!on_moon && (!at_cabin || map.expanded ()))
        update_local_map (r, w, plan (frame.hud.subject_position));
      const std::span<const MapSheet::Mark> marks =
        (!on_moon && (map.picture () || map.painted ()))
          ? map_marks (w, fires)
          : std::span<const MapSheet::Mark> {};
      if (!on_moon && !at_cabin && !navigating)
        add_chart (hud_state, frame, marks);
      hud_state.adventure =
        w.point_scan && !hud.hidden () && !map.open () && !map.expanded () &&
        !(w.phone && w.phone->open ()) && !w.session.logic ().m_game_over &&
        !w.session.logic ().m_sand.active;
      if (w.phone) {
        hud_state.phone_open = w.phone->visible ();
        if (!map.open () && !hud_state.adventure)
          hud.offer ("C", w.phone->open () ? "Close phone" : "Phone");
      }
      if (gallery.tagged) {
        hud_state.notice = "Tagged!   Shift-Tab to play";
        hud_state.notice_age = 1.f * u::s;
      }
      if (platform::voice && w.company.link && w.company.link->peer_count ()) {
        if (const char* status = platform::voice->status ()) {
          hud_state.notice = status;
          hud_state.notice_age = 1.f * u::s;
        } else {
#ifdef __APPLE__
          hud.offer ("Opt+Cmd", "Talk");
#else
          hud.offer ("F5", "Talk");
#endif
        }
      }
      hud.draw (dl, text, hud_state, width, height);
      if (hud_state.adventure)
        adventure_button =
          hud
            .draw_adventure_button (dl,
                                    text,
                                    width,
                                    w.session.carry.load != Load::none &&
                                      !w.session.carry.peer)
            .translated (safe_insets.left, safe_insets.top);
      const auto way = w.session.logic ().m_doing.way;
      if (!hud_state.adventure && !map.open () &&
          (way == Doing::Way::foot || way == Doing::Way::driving ||
           way == Doing::Way::pogo))
        hud.offer ("`", "Vehicles");
      if (!map.open () && !on_moon && (!at_cabin || map.expanded ())) {
        if (navigating)
          draw_navigator (marks);
        else if (const auto& chart_view = hud.last_chart_view ()) {
          // Layer analytic quadratic Bézier rivers, roads, footpaths, and
          // trails directly over the circular minimap relief before the Slug
          // compass bezel, pins, and player chevron are drawn on top.
          r.draw_hud (dl);
          dl.clear ();
          dl.translate (
            in_points (safe_insets.left), in_points (safe_insets.top), 0);
          curves.clear ();
          m_pen.networks (curves,
                          *chart_view,
                          w.world.rivers (),
                          w.world.trails (),
                          w.world.roads (),
                          false,
                          false,
                          m_curve_bounds);
          if (const auto& yard = w.places.boatyard)
            m_pen.waterway (curves, *chart_view, yard->crossing.points);
          footways (w, m_pen, curves, *chart_view);
          if (const auto& route = map.route ())
            m_pen.route (curves, *chart_view, *route);
          curves.translate (in_points (safe_insets.left),
                            in_points (safe_insets.top));
          r.draw_hud_curves (curves);
        }
        if (hud.diagnostics ())
          draw_trail_map (w,
                          dl,
                          width,
                          height,
                          frame.hud.subject_position,
                          frame.hud.subject_heading);
      }
      if (w.phone && !map.open () && !(w.terminal && w.terminal->open ()))
        w.phone->draw (dl, text, hud.font (), width, height, w.phone_context);
      if (w.terminal && !map.open ()) {
        if (w.terminal->open ()) {
          w.terminal->draw (
            dl, text, hud.font (), width, height, w.terminal_context);
        } else if (!on_moon) {
          w.terminal->draw_hud_tracker (dl,
                                        text,
                                        hud.font (),
                                        width,
                                        height,
                                        frame.hud.subject_position,
                                        w.ground.period ());
        }
      }
      if (map.open ())
        draw_map (r, w, marks, hud_width, hud_height);
      if (map.open () || map.expanded ())
        hud.offer ("Escape", "Back");
      else if (!hud_state.adventure && !(w.phone && w.phone->open ()))
        hud.offer ("Escape", "Menu");
      if (!hud_state.adventure && way == Doing::Way::foot &&
          !w.session.logic ().m_camp.resting)
        hud.offer ("Q", "Scan");
    }
    hud.publish_offers ();
    text.translate (in_points (safe_insets.left), in_points (safe_insets.top));

    // Even a clean inspection capture needs this empty HUD pass: it is
    // also the final post-chain composite into the drawable.
    r.draw_hud_text (text);
    r.draw_hud (dl);
    if (reading && !curves.empty ()) {
      curves.translate (in_points (safe_insets.left),
                        in_points (safe_insets.top));
      r.draw_hud_curves (curves);
    }
  }
}
