#include <moppe/game/affordances.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/companionship.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/hola_play.hh>
#include <moppe/game/interaction.hh>
#include <moppe/game/irrigation_play.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/game/rest_visits.hh>
#include <moppe/game/riga_fx.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/riga_reel.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/water_slide.hh>
#include <moppe/game/way_back.hh>
#include <moppe/game/yard.hh>
#include <moppe/game/yard_view.hh>
#include <moppe/map/surface.hh>
#include <moppe/mov/ground_contact.hh>
#include <moppe/shared/atmosphere.hh>
#include <moppe/shared/hola.hh>
#include <moppe/shared/riga_model.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/shared/riga_walk.hh>

#include <tests/game/road_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

namespace moppe::test {
  namespace {
    using namespace game;

    struct RigaVisit {
      static map::SurfaceGeometry flat () {
        map::SurfaceGeometry surface (terrain::TerrainDomain (
          129, 129, spatial_extent_in_metres (Vec3 (256, 0, 256))));
        std::ranges::fill (spatial::get<terrain::surface_elevation> (surface),
                           terrain::surface_elevation_point (10.f * u::m));
        map::rebuild_geometry (surface);
        return surface;
      }

      static WorldParams world () {
        WorldParams w;
        w.map_size = spatial_extent_in_metres (Vec3 (256, 40, 256));
        w.resolution = 129;
        w.water_level = meters_t {};
        return w;
      }

      map::SurfaceGeometry surface = flat ();
      WorldParams params = world ();
      GameSession session { params, surface };
      PlacesPlan places;
      RigaSites sites;
      Surroundings around { .world = &params,
                            .surface = &surface,
                            .places = &places,
                            .riga = &sites,
                            .day_pace = 1. / 120. * u::h / u::s,
                            .day_turning = true };
      GameLogicState& logic = session.logic ();
      RigaPlay& play = logic.m_riga;
      Camp& camp = logic.m_camp;

      RigaVisit () {
        session.start_on_foot ();
        places.period = plan_extent (256.f * u::m, 256.f * u::m);
        const auto east = unit_direction (Vec3 (1, 0, 0));
        auto& f = sites.fukusima.emplace ();
        f.sauna = { position (Vec3 (64, 10, 64)), east };
        f.hammock = { position (Vec3 (255, 10, 14)), east };
        f.bus.at = position (Vec3 (76, 10, 95));
        f.bar.at = position (Vec3 (60, 10, 100));
        f.fire.at = position (Vec3 (62, 10, 88));
        f.treehouse = { position (Vec3 (80, 10, 150)), east };
        auto& k = sites.kalna.emplace ();
        k.beds = { position (Vec3 (120, 10, 120)), east };
        k.second_bed.at = position (Vec3 (123, 10.37f, 122));
        k.hammock.at = position (Vec3 (100, 10, 124));
        k.bench.at = position (Vec3 (99, 10, 154));
        k.plot = { position (Vec3 (133, 10, 108)), east };
        const auto place = [&] (Vec3 p) {
          return RigaFrame { k.plot.world (displacement (p)), east };
        };
        k.container = place ({ -6.060f, 0, -5.21f });
        k.toilet = place ({ -6.94f, 0, -2.91f });
        k.tunnel = place ({ 7.094f, 0, -29.046f });
        k.playhouse = k.platforms = place ({ -3.246f, 0, -18.022f });
        k.sand = place ({ -2.13f, 0, -15.16f });
        k.picnic = place ({ -1.123f, 0, -9.655f });
        k.rear_beds = place ({ 6.925f, 0, -27.434f });
      }

      void stand (const RigaFrame& frame, Vec3 offset = {}) {
        session.walker ().spawn (frame.world (displacement (offset)),
                                 frame.forward);
      }

      KalnaSite& plumb () {
        auto& k = *sites.kalna;
        const auto place = [&] (Vec3 local) {
          local[1] = 0;
          return RigaFrame { k.plot.world (displacement (local)),
                             k.plot.forward };
        };
        k.gate = place (riga_model::k_gate_origin);
        k.beds = place (riga_model::k_beds_origin);
        k.second_bed = place (riga_model::k_second_bed_origin);
        k.bench = place (riga_model::k_bench_origin);
        k.workbench = place (riga_model::k_workbench_origin);
        k.hammock = place (riga_model::k_hammock_origin);
        k.water = waterworks (k, [] (plan_position_t) { return 10.f * u::m; });
        return k;
      }

      void tick (int frames, bool wait = false) {
        for (int i = 0; i < frames; ++i) {
          InputFrame hold;
          if (wait)
            hold.drive = 1.f * control_signal[one];
          logic.m_total_time += (1. / 30.) * si::second;
          tend_by_hand (session, around, hold, (1.f / 30.f) * u::s);
        }
      }

      std::optional<Affordance> offered (Button button = Button::use) {
        return affordances (session, surface, &around).for_button (button);
      }

      void press (Button button = Button::use) {
        InputFrame input;
        input.use = button == Button::use;
        input.light_fire = button == Button::fire;
        input.toggle_mount = button == Button::mount;
        press_buttons (session, surface, &around, input);
      }
    };
  }

  MOPPE_TEST (riga_bench_keeps_the_stones_and_bather_in_the_same_view) {
    RigaVisit v;
    const auto& hut = v.sites.fukusima->sauna;
    v.stand (hut, Vec3 (8.18f, .18f, -3.63f));
    v.press ();
    v.tick (84);
    MOPPE_CHECK (v.camp.hot_stones == hut.world (riga::stones));
    const auto face =
      hut.world (riga::footrest + displacement (Vec3 (0, 1, 0)));
    v.session.set_rooms (
      { { .centre = hut.world (displacement (Vec3 (7.5f, .17f, -4.67f))),
          .x = hut.across (),
          .half_x = 1.6f * u::m,
          .half_z = 2.f * u::m,
          .ceiling = 3.f * u::m,
          .cutaway = true } },
      v.places.period);
    for (auto way :
         { hut.forward, -hut.forward, hut.across (), -hut.across () }) {
      v.session.orbit = way;
      v.session.settle_camera (v.surface);
      const auto& camera = v.session.camera ();
      MOPPE_CHECK (v.session.interior ().has_value ());
      MOPPE_CHECK (direction_value (camera.forward ())[1] < -.70f);
      for (auto subject : { v.camp.hot_stones, face }) {
        const auto sight = direction_of (subject - camera.position ());
        MOPPE_CHECK (dot (direction_value (camera.forward ()),
                          direction_value (sight)) > .88f);
      }
    }
  }

  MOPPE_TEST (hola_pour_heats_only_the_visited_yurt) {
    RigaVisit v;
    auto& plot = v.sites.hola.emplace ().plot;
    plot.at = position (Vec3 (200, 10, 200));
    v.stand (plot, { 5, .16f, -8 });
    v.press ();
    MOPPE_CHECK (v.play.baths[1].heater.steam > proportion_t {});
    MOPPE_CHECK (v.play.baths[0].heater.ladles () == Sauna::bucket_capacity);
    MOPPE_CHECK (!v.play.stove.burning ());
  }

  MOPPE_TEST (hola_cannonball_seats_the_bather_in_that_plunge_below_water) {
    RigaVisit v;
    auto& plot = v.sites.hola.emplace ().plot;
    plot.at = position (Vec3 (200, 10, 200));
    const auto x = hola::pools[1] * hola::mm;
    v.stand (plot, Vec3 (meters_value (x), 1.01f, -5.84f));
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::dip);
    MOPPE_CHECK (v.offered (Button::fire) &&
                 v.offered (Button::fire)->activity == RigaAction::cannonball);
    v.press (Button::fire);
    MOPPE_CHECK (v.camp.resting && v.play.hola.cannonball &&
                 v.play.hola.pool == 1);
    const auto seat = plot.local (v.camp.place_rest.seat, v.places.period);
    MOPPE_CHECK (abs (x_of (seat) - x) < .7f * u::m);
    MOPPE_CHECK (abs (z_of (seat) - hola::plunge_z * hola::mm) < 1.f * u::m);
    // The hips, .62 m above the seat, sit in the water.
    MOPPE_CHECK (y_of (seat) + .62f * u::m < hola::water_line * hola::mm);
    v.tick (100);
    MOPPE_CHECK (v.offered (Button::fire) &&
                 v.offered (Button::fire)->activity == RigaAction::splash);
  }

  MOPPE_TEST (indoor_flumes_land_in_their_own_pools) {
    for (int lane : { 0, 1 })
      for (bool fast : { false, true }) {
        RigaVisit v;
        auto& plot = v.sites.hola.emplace ().plot;
        plot.at = position (Vec3 (200, 10, 200));
        v.stand (
          plot,
          Vec3 (meters_value (hola::pools[lane] * hola::mm), 1.01f, -5.84f));
        v.tick (1);
        v.press (fast ? Button::fire : Button::use);
        MOPPE_CHECK (water_park::riding (v.logic));
        auto start = water_park::rider (v.logic);
        auto end = v.camp.place_rest.seat;
        MOPPE_CHECK (y_of (start) - y_of (end) > (fast ? 8.f : 11.f) * u::m);
        v.tick (fast ? 98 : 155);
        MOPPE_CHECK (!water_park::riding (v.logic));
        MOPPE_CHECK ((water_park::rider (v.logic) - end).magnitude () <
                     .01f * u::m);
        MOPPE_CHECK (v.play.hola.pool == lane);
      }
  }
  MOPPE_TEST (hola_shower_dial_turns_on_the_chosen_shower_only) {
    RigaVisit v;
    auto& site = v.sites.hola.emplace ();
    site.plot.at = position (Vec3 (200, 10, 200));
    v.stand (site.plot,
             Vec3 (hola::showers[1] * .001f, .1f, hola::shower_z * .001f));
    const auto first = v.offered ();
    MOPPE_CHECK (first && first->activity == RigaAction::warm_shower);
    auto uses = hola::uses (v.logic, v.around, site, *first);
    MOPPE_CHECK (uses.size () == 2 &&
                 uses[1].activity == RigaAction::cold_shower);
    Interaction dial;
    dial.show (FixtureChoice {
      hola::fixture_name (*first), site.plot.at, uses, { "Warm", "Icy" } });
    const auto sheet = dial.current ();
    MOPPE_CHECK (sheet && sheet->title == "Shower" &&
                 sheet->options.size () == 3);
    MOPPE_CHECK (dial.answer (sheet, 1));
    const auto choice = dial.outcome ();
    MOPPE_CHECK (choice && choice->kind == Decision::fixture &&
                 choice->act.same_offer (uses[1]));
    perform (v.session, v.surface, &v.around, choice->act);
    const auto& showers = v.play.hola.showers;
    MOPPE_CHECK (showers[1].on && showers[1].cold);
    MOPPE_CHECK (!showers[0].on && !showers[2].on && !showers[3].on);
    uses = hola::uses (v.logic, v.around, site, *v.offered ());
    MOPPE_CHECK (uses.size () == 2 &&
                 uses[0].activity == RigaAction::shower_off &&
                 uses[1].activity == RigaAction::warm_shower);
  }

  MOPPE_TEST (riga_river_bathhouse_has_its_own_stove_bench_and_bucket) {
    RigaVisit v;
    const auto& hut = v.sites.fukusima->sauna;
    v.stand (hut, Vec3 (6.82f, .18f, -1.35f));
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::light);
    v.press ();
    MOPPE_CHECK (v.play.stove.burning () && !v.logic.m_sauna.heat.burning ());
    MOPPE_CHECK (!v.camp.fire);
    v.press (Button::fire);
    MOPPE_CHECK (v.play.stove.logs () == 3);
    v.stand (hut, Vec3 (8.18f, .18f, -3.63f));
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::bathe);
    v.press ();
    v.tick (78, true);
    MOPPE_CHECK (v.play.in_hot_room && v.camp.resting);
    MOPPE_CHECK (v.camp.place_rest.seat == hut.world (riga::footrest));
    MOPPE_CHECK (v.play.stove.stones > sauna_celsius (150.f));
    MOPPE_CHECK (v.logic.m_sauna.heat.stones == sauna_celsius (5.f));
    v.tick (45);
    MOPPE_CHECK (v.offered (Button::fire) &&
                 v.offered (Button::fire)->activity == RigaAction::pour);
    v.press (Button::fire);
    v.tick (9);
    MOPPE_CHECK (v.play.pouring && v.play.stove.ladles () == 10);
    v.press ();
    v.tick (36);
    MOPPE_CHECK (!v.play.pouring && v.play.stove.ladles () == 10);
    v.press ();
    v.tick (90);
    v.press (Button::fire);
    v.tick (33);
    MOPPE_CHECK (v.play.stove.steam > .15f * proportion[one]);
    MOPPE_CHECK (v.play.stove.ladles () == 9);
    MOPPE_CHECK (v.logic.m_canteen.state == Canteen::State::empty);
    v.press ();
    MOPPE_CHECK (!v.camp.resting);
    v.stand (hut);
    v.tick (1);
    MOPPE_CHECK (!v.play.in_hot_room);
  }

  MOPPE_TEST (riga_guest_hammock_crosses_the_seam_without_moving_camp) {
    RigaVisit v;
    const auto& k = *v.sites.kalna;
    const auto own = riga::hammock (k.bench, false);
    v.camp.hung = true;
    v.camp.hammock = own;
    auto bed = v.sites.fukusima->hammock;
    bed.at = position (Vec3 (-1, 10, 14));
    v.stand (bed, Vec3 (0, 0, 1));
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::sleep);
    const auto then = v.logic.m_day_hours;
    v.press ();
    v.tick (300);
    MOPPE_CHECK (v.camp.resting && v.camp.guest_bed);
    MOPPE_CHECK (v.logic.m_day_hours > then + 1. * si::hour);
    MOPPE_CHECK (hammock_load (v.camp, v.logic.m_total_time) ==
                 1.f * proportion[one]);
    MOPPE_CHECK (hammock_distance (v.camp.active_bed (), bed.at) < .1f * u::m);
    MOPPE_CHECK (same_hammock_trees (v.camp.hammock, own));
    v.press (Button::mount);
    v.tick (90);
    MOPPE_CHECK (!v.camp.resting && !v.camp.guest_bed);
    MOPPE_CHECK (v.camp.hung && same_hammock_trees (v.camp.active_bed (), own));
    v.camp.hung = false;
    v.stand (k.hammock);
    v.press ();
    v.tick (90);
    MOPPE_CHECK (!v.camp.hung && v.camp.has_bed () && v.camp.resting);
    v.press ();
    v.tick (90);
    MOPPE_CHECK (!v.camp.has_bed () && !v.camp.resting);
  }

  MOPPE_TEST (riga_the_treehouse_mattress_is_only_reachable_upstairs) {
    RigaVisit v;
    const auto room = treehouse_frame (*v.sites.fukusima);
    v.stand (room, Vec3 (-.792f, 0, -1.25f));
    MOPPE_CHECK (!v.offered () ||
                 v.offered ()->verb != Affordance::Verb::visit_riga);
    v.stand (room, Vec3 (-.792f, 2.329f, -1.25f));
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::loft);
    v.press ();
    v.tick (240);
    MOPPE_CHECK (v.camp.resting &&
                 v.camp.place_rest.kind == PlaceRest::Kind::shelter);
    MOPPE_CHECK (v.camp.place_rest.seat == room.world (riga::mattress));
    MOPPE_CHECK (v.logic.m_day_haste > 20.f * scale_factor[one]);
    v.press ();
    MOPPE_CHECK (!v.camp.resting);
  }

  MOPPE_TEST (riga_pit_click_cooks_without_dousing_the_fire) {
    RigaVisit v;
    const auto& pit = v.sites.fukusima->fire;
    const auto flames = pit.world (riga::hearth);
    const auto point = [&] {
      std::optional<Affordance> hit;
      riga::targets (
        v.session,
        v.around,
        flames,
        1.f * u::m,
        [&] (
          position_t target, position_t, meters_t, const Affordance& action) {
          if ((target - flames).magnitude () < .1f * u::m)
            hit = action;
        });
      return hit;
    };
    v.stand (pit, Vec3 (0, 0, 1.32f));
    v.logic.m_basket.eggs = 1;
    auto light = point ();
    MOPPE_CHECK (light && light->activity == RigaAction::light_pit);
    perform (v.session, v.surface, &v.around, *light);
    const auto catching = point ();
    MOPPE_CHECK (catching && catching->refused &&
                 catching->verb == Affordance::Verb::cook);
    v.tick (120);
    const auto fry = point ();
    MOPPE_CHECK (fry && !fry->refused && fry->verb == Affordance::Verb::cook);
    const auto alt = v.offered (Button::fire);
    MOPPE_CHECK (alt && alt->activity == RigaAction::douse_pit);
    v.logic.m_basket.eggs = 0;
    const auto douse = point ();
    MOPPE_CHECK (douse && douse->activity == RigaAction::douse_pit);
    MOPPE_CHECK (
      !affordances (v.session, v.surface, &v.around).matching (*fry));
    v.logic.m_basket.eggs = 1;
    MOPPE_CHECK (affordances (v.session, v.surface, &v.around)
                   .matching (*fry)
                   .has_value ());
    perform (v.session, v.surface, &v.around, *fry);
    MOPPE_CHECK (v.camp.pan.on && v.camp.pan.eggs == 1 &&
                 v.play.pit.burning ());
    MOPPE_CHECK (y_of (v.camp.pan.place) >= y_of (pit.at) + .85f * u::m);
    MOPPE_CHECK (!point ());
  }

  MOPPE_TEST (riga_dj_pit_and_bar_follow_their_own_models) {
    RigaVisit v;
    const auto& f = *v.sites.fukusima;
    v.stand (f.bus, Vec3 (-2.f, 0, 0));
    const auto start = v.offered ();
    MOPPE_CHECK (start && start->activity == RigaAction::start_record);
    v.press ();
    MOPPE_CHECK (v.play.playing);
    const auto stop = v.offered ();
    MOPPE_CHECK (stop && stop->activity == RigaAction::stop_record);
    v.stand (f.fire, Vec3 (0, 0, 1.3f));
    perform (v.session, v.surface, &v.around, *stop);
    MOPPE_CHECK (v.play.playing);
    v.press (Button::fire);
    v.tick (120);
    MOPPE_CHECK (v.play.pit.burning () && !v.camp.fire);
    MOPPE_CHECK (fire_at_hand (v.session, v.around) ==
                 f.fire.world (riga::hearth));
    v.logic.m_basket.eggs = 1;
    MOPPE_CHECK (v.offered () && v.offered ()->verb == Affordance::Verb::cook);
    v.press ();
    MOPPE_CHECK (v.camp.pan.on);
    v.stand (f.bar, Vec3 (.25f, 0, 3.2f));
    v.press ();
    MOPPE_CHECK (v.logic.m_canteen.state == Canteen::State::filtered);
    v.stand (f.bus, Vec3 (-2.f, 0, 0));
    v.press ();
    MOPPE_CHECK (!v.play.playing);
  }

  MOPPE_TEST (riga_bed_and_tap_can_both_be_used_at_the_front_box) {
    RigaVisit v;
    const auto& k = v.plumb ();
    const auto& post = k.water.taps ()[0];
    v.stand (post.base, Vec3 (0, 0, .786f));
    const auto use = v.offered ();
    MOPPE_CHECK (use && irrigation_play::bed_tap (*use));
    v.stand (riga::tomato_bed (k, 0), Vec3 (0, -.49f, 1.08f));
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::water);
    auto nearby = affordances (v.session, v.surface, &v.around);
    MOPPE_CHECK (nearby.matching (*use).has_value ());
    v.play.water.hose = irrigation::Place::hand;
    MOPPE_CHECK (v.offered () &&
                 v.offered ()->activity == RigaAction::irrigate);
    MOPPE_CHECK (v.offered (Button::mount) &&
                 irrigation_play::bed_tap (*v.offered (Button::mount)));
  }

  MOPPE_TEST (riga_kalna_tomatoes_ripen_while_the_gardener_naps) {
    RigaVisit v;
    const auto& k = *v.sites.kalna;
    v.stand (k.beds, Vec3 (.9f, 0, 0));
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::water);
    v.press ();
    MOPPE_CHECK (v.play.beds[0].care () == garden::Care::growing);
    MOPPE_CHECK (v.offered () && v.offered ()->refused);
    v.stand (k.hammock);
    v.press ();
    v.tick (270);
    v.press ();
    v.tick (90);
    v.stand (k.beds);
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::harvest);
    v.press ();
    MOPPE_CHECK (v.play.beds[0].care () == garden::Care::water &&
                 v.play.beds[0].ripe < .2f * proportion[one]);
    MOPPE_CHECK (v.play.beds[1].ripe == 1.f * proportion[one]);
    v.logic.m_weather.rain = 1.f * scale_factor[one];
    v.tick (60);
    MOPPE_CHECK (v.play.beds[0].care () == garden::Care::growing);
    v.stand (k.bench, Vec3 (.9f, 0, 0));
    v.press ();
    MOPPE_CHECK (v.camp.resting &&
                 v.camp.place_rest.kind == PlaceRest::Kind::bench);
  }

  MOPPE_TEST (kalna_friends_tend_the_same_tomatoes) {
    RoadFixture flat ([] (float, float) { return 10.f * u::m; },
                      256.f * u::m,
                      17,
                      1.f * u::m,
                      20.f * u::m);
    const WorldSummary world { .tag = world_tag ("kalna") };
    MemoryHub hub ({ .latency = .05 * si::second,
                     .jitter = .03 * si::second,
                     .loss = .15f * proportion[one] });
    MushroomPatch mushrooms;
    std::array<RigaVisit, 2> visits;
    std::array<Companionship, 2> friends;
    for (int i = 0; i < 2; ++i) {
      friends[i].link = CompanionLink::attach (
        hub.join (std::to_string (i)), [&] { return hub.now (); }, 100 + i);
      friends[i].link->set_world (world);
    }
    const auto exchange = [&] {
      for (int tick = 0; tick < 90; ++tick) {
        hub.advance (1. / 60 * si::second);
        for (int i = 0; i < 2; ++i) {
          friends[i].hear (mushrooms, world);
          friends[i].follow (
            visits[i].session, world, flat.ground (), false, 1.f / 60 * u::s);
        }
      }
    };
    auto& [a, b] = visits;
    const auto& k = *a.sites.kalna;
    a.stand (k.beds);
    b.stand (k.second_bed);
    const auto snapshot = [&] {
      return Companionship::snapshot_of (a.session, world, false);
    };
    MOPPE_CHECK (!snapshot ().garden);
    // Work different beds before the first exchange.
    a.press ();
    b.press ();
    auto packet = encode (snapshot ());
    const auto sent = decode (packet);
    MOPPE_CHECK (sent && sent->garden);
    packet.pop_back ();
    MOPPE_CHECK (!decode (packet));
    exchange ();
    MOPPE_CHECK (b.play.beds[0].care () == garden::Care::growing);
    MOPPE_CHECK (a.play.beds[1].care () == garden::Care::water);
    MOPPE_CHECK (a.play.beds[1].picked < play_time (0.));

    // Only one clock advances. The other player picks the ripe tomato.
    a.tick (90);
    exchange ();
    MOPPE_CHECK (a.play.beds[0].ripe > .32f * proportion[one] &&
                 b.play.beds[0].ripe == a.play.beds[0].ripe);
    a.stand (k.hammock);
    a.press ();
    a.tick (270);
    exchange ();
    b.stand (k.beds);
    MOPPE_CHECK (b.offered () && b.offered ()->activity == RigaAction::harvest);
    b.press ();
    exchange ();
    MOPPE_CHECK (a.play.beds[0].care () == garden::Care::water &&
                 b.play.beds[0].care () == garden::Care::water);
    a.play.beds[0].wet (garden::CropBed::dose / 3);
    exchange ();
    MOPPE_CHECK (b.play.beds[0].moisture == garden::CropBed::dose / 3);
    b.press ();
    exchange ();
    MOPPE_CHECK (a.play.beds[0].care () == garden::Care::growing);
    a.logic.m_weather.rain = 1.f * scale_factor[one];
    a.tick (1);
    exchange ();
    MOPPE_CHECK (b.play.beds[1].care () == garden::Care::growing);
  }

  MOPPE_TEST (riga_pointer_targets_are_reachable_in_the_walkers_image) {
    RigaVisit v;
    v.stand (v.sites.fukusima->sauna, Vec3 (5.76f, .18f, -.64f));
    std::vector<std::pair<position_t, Affordance>> offered;
    riga::targets (v.session,
                   v.around,
                   v.session.walker ().position (),
                   122.f * u::m,
                   [&] (position_t target,
                        position_t feet,
                        meters_t radius,
                        const Affordance& a) {
                     MOPPE_CHECK (radius > meters_t {});
                     // The last pickable point on the slide is beyond
                     // the foot of the stairs, on the low runout.
                     const auto range = a.activity == RigaAction::slide
                                          ? 3.4f * u::m
                                          : 3.f * u::m;
                     MOPPE_CHECK ((target - feet).magnitude () < range);
                     offered.emplace_back (feet, a);
                   });
    const auto includes = [&] (RigaAction activity, unsigned slot = 0) {
      return std::ranges::any_of (offered, [&] (const auto& pair) {
        return pair.second.activity == activity && pair.second.object == slot;
      });
    };
    MOPPE_CHECK (includes (RigaAction::sleep, 0));
    MOPPE_CHECK (includes (RigaAction::sleep, 1));
    MOPPE_CHECK (includes (RigaAction::light));
    MOPPE_CHECK (includes (RigaAction::bathe));
    MOPPE_CHECK (includes (RigaAction::light_pit));
    MOPPE_CHECK (includes (RigaAction::start_record));
    MOPPE_CHECK (includes (RigaAction::tap));
    MOPPE_CHECK (includes (RigaAction::water));
    MOPPE_CHECK (includes (RigaAction::harvest, 1));
    for (unsigned i = 0; i < yard::seat_count; ++i)
      MOPPE_CHECK (includes (RigaAction::sit, i));
    for (auto door : { yard::store, yard::tunnel, yard::toilet })
      MOPPE_CHECK (includes (RigaAction::open, door));
    MOPPE_CHECK (includes (RigaAction::sand));
    MOPPE_CHECK (includes (RigaAction::sand, 1));
    MOPPE_CHECK (includes (RigaAction::sand, 2));
    MOPPE_CHECK (includes (RigaAction::slide));
    MOPPE_CHECK (!includes (RigaAction::lift));
    for (const auto& [stance, expected] : offered) {
      v.stand ({ .at = stance });
      const auto here = affordances (v.session, v.surface, &v.around);
      MOPPE_CHECK (here.matching (expected).has_value ());
    }
  }

  MOPPE_TEST (riga_a_click_begins_sand_play_without_a_key) {
    RigaVisit v;
    const auto tray = sand::frame (*v.sites.kalna);
    v.stand (tray, Vec3 (0, 0, 1.32f));
    const auto a = affordances (v.session, v.surface, &v.around).prompt ();
    MOPPE_CHECK (a && a->activity == RigaAction::sand && !a->button);
    v.press ();
    MOPPE_CHECK (!v.logic.m_sand.active);
    perform (v.session, v.surface, &v.around, *a);
    MOPPE_CHECK (v.logic.m_sand.active);
    v.tick (20);
    const auto depth = v.logic.m_sand.depth;
    leave_visit (v.session);
    MOPPE_CHECK (!v.logic.m_sand.active && v.logic.m_sand.depth == depth);
  }

  MOPPE_TEST (little_country_under_the_deck_leaves_the_garden_intact) {
    RigaVisit v;
    v.stand (v.sites.kalna->playhouse, Vec3 (-.35f, 0, 1.42f));
    auto& tray = v.logic.m_sand;
    sand::begin (tray);
    sand::end (tray);
    const auto sand_before = tray.depth;
    v.press ();
    auto& p = tray.country;
    MOPPE_CHECK (tray.active && p.active);
    country::action (p, country::scoop, true);
    v.tick (90);
    MOPPE_CHECK (p.course.bed[9] > 0 && p.course.bed[23] == 0);
    leave_visit (v.session);
    MOPPE_CHECK (!tray.active && !p.active && tray.depth == sand_before);
    v.press ();
    MOPPE_CHECK (p.active && p.course.bed[9] > 0);
  }

  MOPPE_TEST (little_country_scrub_and_spring_land_on_the_planks) {
    for (bool hold : { false, true }) {
      SandPlay tray;
      country::enter (tray);
      auto& p = tray.country;
      country::lay (p, country::bridge);
      p.course.planks = country::bank - country::dock - 1;
      p.bike.x = country::dock * country::pitch;
      country::action (p, country::ride_on, true);
      sand::step (tray, .25f * u::s);
      sand::step (tray, .25f * u::s);
      const auto start = p.bike.x;
      country::action (p, country::jump, true);
      if (!hold)
        country::action (p, country::jump, false);
      auto peak = country::road;
      bool pushed = false;
      for (int i = 0; i < 90; ++i) {
        sand::step (tray, 1.f / 120 * u::s);
        if (peak == country::road && p.bike.y == peak &&
            p.bike.tilt > .15f * u::rad) {
          const auto rear = country::chassis (p.course, p.bike) -
                            country::axle * libm::sin (p.bike.tilt);
          MOPPE_CHECK (abs (rear - peak) < .1f * country::mm);
          pushed = true;
        }
        peak = std::max (peak, p.bike.y);
        if (peak > country::road && p.bike.y == country::road)
          break;
      }
      const auto rise = peak - country::road;
      MOPPE_CHECK (pushed);
      MOPPE_CHECK (rise > (hold ? 9 : 3) * country::mm);
      MOPPE_CHECK (rise < (hold ? 12 : 6) * country::mm);
      MOPPE_CHECK (p.bike.y == country::road);
      MOPPE_CHECK (abs (p.bike.tilt) < .13f * u::rad);
      MOPPE_CHECK (p.bike.x - start < 4 * country::pitch);
      sand::step (tray, .2f * u::s);
      MOPPE_CHECK (p.bike.y == country::road);
    }
  }

  MOPPE_TEST (little_country_tyres_clear_the_cut_at_display_rates) {
    for (auto [crossing, start] : { std::pair { country::gorge, 3 },
                                    std::pair { country::mountain, 7 },
                                    std::pair { country::bridge, 18 } }) {
      country::Bike reference;
      for (int hz : { 120, 180, 240 }) {
        SandPlay tray;
        country::enter (tray);
        auto& p = tray.country;
        country::lay (p, crossing);
        const auto& b = p.bike;
        const bool ramp = crossing == country::bridge;
        if (ramp)
          p.course.planks = country::bank - country::dock - 2;
        p.bike.x = start * country::pitch;
        country::action (p, country::ride_on, true);
        auto previous = b.y;
        for (int i = 0; i < 3 * hz / 2; ++i) {
          if (ramp && i == 4 * hz / 5)
            country::action (p, country::jump, true);
          sand::step (tray, (1.f / hz) * u::s);
          const auto y = country::chassis (p.course, b);
          for (int end : { -1, 1 }) {
            const auto x = b.x + end * country::axle * libm::cos (b.tilt);
            const auto tyre = y + end * country::axle * libm::sin (b.tilt);
            MOPPE_CHECK (tyre + .01f * country::mm >=
                         country::height (p.course, x));
          }
          if (crossing == country::gorge) {
            MOPPE_CHECK (y <= previous + .01f * country::mm);
            if (b.y < country::road && b.y > country::floor)
              MOPPE_CHECK (p.air > seconds_t {});
          }
          previous = y;
        }
        if (crossing == country::mountain)
          MOPPE_CHECK (b.x + country::axle <= 10 * country::pitch);
        if (crossing == country::gorge)
          MOPPE_CHECK (b.y == country::floor);
        if (hz == 120)
          reference = b;
        else
          MOPPE_CHECK (b.x == reference.x && b.y == reference.y);
      }
    }
  }

  MOPPE_TEST (little_country_jump_the_last_gap_or_finish_the_bridge) {
    for (int press : { -1, 96, 120 }) {
      SandPlay tray;
      country::enter (tray);
      auto& p = tray.country;
      country::lay (p, country::bridge);
      p.course.planks = country::bank - country::dock - 2;
      p.bike.x = 18 * country::pitch;
      country::action (p, country::ride_on, true);
      for (int i = 0; i < 180; ++i) {
        if (i == press)
          country::action (p, country::jump, true);
        sand::step (tray, 1.f / 120 * u::s);
      }
      // A pump on the raised plank clears the water. Coasting or
      // pressing 200 ms late leaves the rider below the far bank.
      MOPPE_CHECK ((p.bike.x > country::bank * country::pitch) ==
                   (press == 96));
      MOPPE_CHECK ((p.bike.y == country::road) == (press == 96));
    }
  }

  MOPPE_TEST (little_country_five_crossings_and_a_second_turn) {
    SandPlay tray;
    country::enter (tray);
    auto& p = tray.country;
    auto& c = p.course;
    const auto wait = [&] (int ticks) {
      while (ticks-- > 0)
        sand::step (tray, 1.f / 120 * u::s);
    };
    const auto stroke = [&] (int at) {
      const auto target = at * country::pitch;
      const auto key =
        c.bucket < target ? country::swing_right : country::swing_left;
      country::action (p, key, true);
      for (int i = 0; i < 900 && abs (c.bucket - target) > 1.2f * country::mm;
           ++i)
        wait (1);
      country::action (p, key, false);
      country::action (p, country::scoop, true);
      wait (120);
    };
    const auto ride = [&] (int next) {
      country::action (p, country::ride_on, true);
      wait (1200);
      country::action (p, country::ride_on, false);
      wait (170);
      MOPPE_CHECK (c.crossing == next);
    };
    for (int at : { 9, 34, 9, 34, 23, 34, 23 })
      stroke (at);
    ride (country::mountain);
    stroke (9);
    stroke (12);
    ride (country::keep);
    for (int i = 0; i < 3; ++i) {
      stroke (18);
      stroke (34);
    }
    ride (country::bridge);
    for (int i = 13; i <= 22; ++i) {
      stroke (5);
      stroke (i);
    }
    ride (country::ferry);
    country::action (p, country::ride_on, true);
    wait (274);
    country::action (p, country::ride_on, false);
    wait (40);
    stroke (12);
    MOPPE_CHECK (!p.bike.aboard);
    country::action (p, country::signal, true);
    p.bike.x = country::dock * country::pitch;
    wait (60);
    MOPPE_CHECK (abs (p.bike.tilt) < .01f * u::rad);
    stroke (12);
    MOPPE_CHECK (p.bike.aboard);
    stroke (26);
    ride (country::garden);
    MOPPE_CHECK (c.hose && c.water > country::floor);
    country::action (p, country::replay, true);
    MOPPE_CHECK (c.crossing == country::gorge && !c.hose && !p.bike.done);
  }

  MOPPE_TEST (riga_mount_the_digger_beside_the_sand_and_leave) {
    RigaVisit v;
    const auto tray = sand::frame (*v.sites.kalna);
    v.stand (tray, Vec3 (0, 0, 1.32f));
    const auto ride = v.offered (Button::mount);
    MOPPE_CHECK (ride && ride->activity == RigaAction::sand && ride->object);
    v.press (Button::mount);
    MOPPE_CHECK (v.logic.m_sand.active && v.logic.m_sand.digger.riding);
    v.tick (20);
    leave_visit (v.session);
    MOPPE_CHECK (!v.logic.m_sand.active && !v.logic.m_sand.digger.riding);
  }

  MOPPE_TEST (riga_six_seats_get_up_beside_the_right_furniture) {
    for (unsigned i = 0; i < yard::seat_count; ++i) {
      RigaVisit v;
      const auto site = yard::seat (*v.sites.kalna, i);
      v.stand (site, Vec3 (0, 0, .56f));
      const auto start = v.session.walker ().position ();
      const auto sit = v.offered ();
      MOPPE_CHECK (sit && sit->activity == RigaAction::sit && sit->object == i);
      v.press ();
      v.tick (60);
      MOPPE_CHECK (v.camp.resting);
      MOPPE_CHECK (v.camp.place_rest.seat == site.at);
      MOPPE_CHECK (v.camp.place_rest.forward == site.forward);
      v.press ();
      MOPPE_CHECK (!v.camp.resting);
      v.tick (60);
      MOPPE_CHECK (v.session.walker ().position () == start);
    }
  }

  MOPPE_TEST (riga_store_rechecks_doors_and_barrows_on_arrival) {
    RigaVisit v;
    const auto& k = *v.sites.kalna;
    auto& play = v.play.yard;
    const auto sill = yard::threshold (k, yard::store);
    const auto wheel = yard::barrow (k, play);
    v.stand (wheel, Vec3 (0, 0, -1.05f));
    MOPPE_CHECK (!v.offered () || v.offered ()->activity != RigaAction::lift);
    v.stand (sill, Vec3 (0, 0, 1.55f));
    const auto open = v.offered ();
    MOPPE_CHECK (open && open->activity == RigaAction::open);
    v.press ();
    v.tick (9);
    MOPPE_CHECK (play.doors[0].travel > proportion_t {} &&
                 play.doors[0].travel < 1.f * proportion[one]);
    v.tick (30);
    MOPPE_CHECK (play.doors[0].open);
    perform (v.session, v.surface, &v.around, *open);
    MOPPE_CHECK (play.doors[0].open);
    // Standing on the sill, the lifted hand prefers the handles over
    // trying to close a pair of steel doors on ourselves.
    v.stand (sill, Vec3 (0, 0, .14f));
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::lift);
    v.stand (wheel, Vec3 (0, 0, -1.05f));
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::lift);
    v.press ();
    MOPPE_CHECK (play.pushing && play.pulling_out);
    v.press ();
    MOPPE_CHECK (!play.pushing && play.parked);
    v.press ();
    MOPPE_CHECK (play.pushing);
    leave_visit (v.session);
    MOPPE_CHECK (!play.pushing && play.parked && !play.sliding);
    v.stand (sill, Vec3 (0, 0, 1.55f));
    v.press ();
    v.tick (40);
    MOPPE_CHECK (!play.doors[0].open &&
                 play.doors[0].travel == proportion_t {});
    MOPPE_CHECK (!v.offered () || v.offered ()->activity != RigaAction::lift);
    riga::targets (v.session,
                   v.around,
                   v.session.walker ().position (),
                   9.f * u::m,
                   [] (position_t, position_t, meters_t, const Affordance& a) {
                     MOPPE_CHECK (a.activity != RigaAction::lift);
                   });
  }

  MOPPE_TEST (riga_doors_wait_for_the_whole_swing_to_clear) {
    RigaVisit v;
    const auto& k = *v.sites.kalna;
    auto& play = v.play.yard;
    const auto period = v.places.period;
    for (auto door : { yard::store, yard::tunnel, yard::toilet }) {
      const auto sill = yard::threshold (k, door);
      const auto place = [&] (Vec3 p) { return sill.world (displacement (p)); };
      const auto clear = place (Vec3 (0, 0, 1.5f));
      const auto arc = place (Vec3 (.36f, 0, .57f));
      play.doors[door].open = true;
      play.parked.reset ();
      MOPPE_CHECK (yard::clear (k, play, door, clear, period));
      MOPPE_CHECK (!yard::clear (k, play, door, arc, period));
      play.parked = RigaFrame { arc, sill.across () };
      MOPPE_CHECK (!yard::clear (k, play, door, clear, period));
      play.doors[door].open = false;
      MOPPE_CHECK (!yard::clear (k, play, door, clear, period));
    }
  }

  MOPPE_TEST (riga_high_camera_clears_the_chute_and_open_jambs) {
    RigaVisit v;
    const auto& k = v.plumb ();
    auto& play = v.play.yard;
    const auto period = v.places.period;
    const auto down = unit_direction (Vec3 (0, -1, 0));
    const auto keep = [&] (position_t p, direction_t look) {
      return yard::keep_overhead (k, play, p, look, period);
    };
    for (const auto t : { seconds_t {}, yard::ride_time }) {
      const auto point = yard::slide (k, t).at;
      MOPPE_CHECK (keep (point, down));
      MOPPE_CHECK (!keep (point, k.plot.forward));
    }
    MOPPE_CHECK (!keep (k.gate.at, down));
    const auto toward = unit_direction (
      normalized (-direction_value (k.gate.forward) + Vec3 (0, -.7f, 0)));
    const auto near = k.gate.world (displacement (Vec3 (-.84f, 0, 1.58f)));
    const auto far = k.gate.world (displacement (Vec3 (-.84f, 0, 5.1f)));
    MOPPE_CHECK (keep (near, toward));
    MOPPE_CHECK (!keep (near, -k.gate.forward));
    MOPPE_CHECK (!keep (far, toward));
    for (auto door : { yard::store, yard::tunnel, yard::toilet }) {
      const auto sill = yard::threshold (k, door);
      const auto exit = sill.world (displacement (Vec3 (0, 0, 2.71f)));
      MOPPE_CHECK (!keep (exit, -sill.forward));
      play.doors[door] = { true, 1.f * proportion[one] };
      MOPPE_CHECK (keep (exit, -sill.forward));
      MOPPE_CHECK (!keep (exit, sill.forward));
    }
  }

  MOPPE_TEST (riga_side_view_follows_the_walker_out_of_the_container) {
    RigaVisit v;
    auto& session = v.session;
    const auto& k = *v.sites.kalna;
    const auto box = yard::room (k, yard::store);
    const auto period = v.places.period;
    std::vector<IndoorRoom> rooms;
    add_riga_rooms (v.sites, rooms);
    session.set_rooms (std::move (rooms), period);
    v.play.yard.doors[yard::store] = { true, 1.f * proportion[one] };
    mov::TrunkField field;
    field.set_trunks ({}, period);
    yard::obstacles (field, 42, k, v.play.yard, period);
    field.focus (box.at);

    // Look across the open doors, walk past a leaf and stop. If the
    // camera keeps framing the doorway, the walker leaves the screen.
    auto& walker = session.walker ();
    walker.spawn (box.world (displacement (2.55f * u::m, {}, {})),
                  box.across ());
    session.orbit = box.forward;
    session.adventure.emplace ();
    session.settle_camera (v.surface);
    MOPPE_CHECK (session.interior ().has_value ());
    constexpr auto dt = (1.f / 60) * u::s;
    auto& camera = session.camera ();
    for (int i = 0; i < 180; ++i) {
      walker.set_walk ((i < 74 ? 1.f : 0.f) * control_signal[one]);
      walker.update (dt, v.surface, v.params, &field);
      session.follow_camera (v.surface, dt);
      if (!session.interior ())
        camera.keep_clear (field);
      const auto to_actor = session.camera_rig ().pivot - camera.position ();
      MOPPE_CHECK (dot (direction_value (direction_of (to_actor)),
                        direction_value (camera.forward ())) > .9f);
    }
    MOPPE_CHECK (x_of (box.local (walker.position (), period)) > 5.3f * u::m);
    MOPPE_CHECK (!session.interior ());
    MOPPE_CHECK (camera.state ().boom > 4.f * u::m);
  }

  MOPPE_TEST (riga_slide_follows_the_profile_and_returns_control) {
    RigaVisit v;
    const auto& k = *v.sites.kalna;
    auto& play = v.play.yard;
    const auto deck = yard::platform (k);
    v.stand (deck, Vec3 (-1.28f, 0, -1.31f));
    MOPPE_CHECK (!v.offered () || v.offered ()->activity != RigaAction::slide);
    v.stand (deck, Vec3 (-1.28f, 1.25f, -1.31f));
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::slide);
    v.press ();
    MOPPE_CHECK (play.sliding);
    const auto feet = [&] {
      return deck.local (v.session.walker ().position (), v.places.period);
    };
    auto last = feet ();
    for (int i = 0; i < 80; ++i) {
      v.tick (1);
      const auto now = feet ();
      MOPPE_CHECK (x_of (now) >= x_of (last) - .001f * u::m);
      MOPPE_CHECK (y_of (now) <= y_of (last) + .001f * u::m);
      MOPPE_CHECK_NEAR (meters_value (z_of (now)), -1.30f, .001f);
      last = now;
    }
    MOPPE_CHECK (!play.sliding);
    MOPPE_CHECK (x_of (last) > 2.5f * u::m && abs (y_of (last)) < .01f * u::m);
    v.stand (deck, Vec3 (-1.28f, 1.25f, -1.31f));
    v.press ();
    MOPPE_CHECK (play.sliding);
    leave_visit (v.session);
    MOPPE_CHECK (!play.sliding);
  }

  MOPPE_TEST (riga_yard_sounds_follow_motion_and_audio_blocks) {
    for (auto component : { &YardSound::hinge,
                            &YardSound::impact,
                            &YardSound::gravel,
                            &YardSound::slide,
                            &YardSound::grains }) {
      Atmosphere whole, blocks, silent;
      Soundscape scene;
      scene.yard.*component = 1.f * proportion[one];
      silent.listen (scene);
      scene.yard.source = { .92f * proportion[one],
                            .76f * control_signal[one] };
      whole.listen (scene);
      blocks.listen (scene);
      std::array<platform::Audio::Stereo, 4800> a, b, background;
      whole.mix (a);
      blocks.mix (std::span (b).first (339));
      blocks.mix (std::span (b).subspan (339));
      silent.mix (background);
      MOPPE_CHECK (a == b);
      magnitude_t left {}, right {};
      for (std::size_t i = 0; i < a.size (); ++i) {
        const auto l = a[i][0] - background[i][0];
        const auto r = a[i][1] - background[i][1];
        left += l * l * one;
        right += r * r * one;
      }
      MOPPE_CHECK (right > left && left > .0001f * one);
    }
  }

  MOPPE_TEST (riga_dj_music_pans_and_keeps_time_across_audio_callback_sizes) {
    Atmosphere whole, split;
    Soundscape scene;
    scene.decks = { 1.f * proportion[one], .78f * control_signal[one] };
    scene.set_age = 2.5f * u::s;
    whole.listen (scene);
    split.listen (scene);
    const auto energy = [&] {
      std::array<platform::Audio::Stereo, 4800> a, b;
      whole.mix (a);
      split.mix (std::span (b).first (923));
      split.mix (std::span (b).subspan (923));
      MOPPE_CHECK (a == b);
      magnitude_t l {}, r {};
      for (auto [left, right] : a) {
        l += left * left * one;
        r += right * right * one;
      }
      if (r > .01f * one)
        MOPPE_CHECK (r > l);
      return l + r;
    };
    MOPPE_CHECK (energy () > .01f * one);
    whole.listen ({});
    split.listen ({});
    for (int i = 0; i < 9; ++i)
      energy ();
    MOPPE_CHECK (energy () == magnitude_t {});
  }

  MOPPE_TEST (riga_travel_leaves_the_pose_behind_and_keeps_both_fires) {
    RoadFixture flat ([] (float, float) { return 10.f * u::m; },
                      256.f * u::m,
                      129,
                      meters_t {},
                      40.f * u::m);
    RigaVisit v;
    const auto& f = *v.sites.fukusima;
    const auto jump = [&] {
      teleport_to (v.session, flat.ground (), plan_position (35.f, 42.f));
      MOPPE_CHECK (!v.camp.resting && !v.camp.guest_bed);
      MOPPE_CHECK (v.camp.place_rest.kind == PlaceRest::Kind::none);
      MOPPE_CHECK (v.logic.m_day_haste == 1.f * scale_factor[one]);
      MOPPE_CHECK (hammock_load (v.camp, v.logic.m_total_time) ==
                   proportion_t {});
      MOPPE_CHECK (!v.play.pouring && !v.play.in_hot_room);
    };
    const auto own = riga::hammock (v.sites.kalna->bench, false);
    v.camp.hung = true;
    v.camp.hammock = own;
    v.stand (f.hammock);
    v.press ();
    v.tick (210);
    MOPPE_CHECK (v.camp.resting && v.camp.guest_bed);
    MOPPE_CHECK (v.logic.m_day_haste > 10.f * scale_factor[one]);
    jump ();
    MOPPE_CHECK (same_hammock_trees (v.camp.active_bed (), own));
    v.stand (f.sauna, Vec3 (6.82f, .18f, -1.35f));
    v.press ();
    for (int frames : { 8, 25 }) {
      v.stand (f.sauna, Vec3 (8.18f, .18f, -3.63f));
      v.press ();
      // Heat the room on the first visit. On return, use the same
      // charge without running it down a second time.
      v.tick (88, frames == 8);
      v.press (Button::fire);
      v.tick (frames);
      MOPPE_CHECK (v.play.in_hot_room && v.play.pouring);
      const auto flame = v.play.stove.flame;
      jump ();
      MOPPE_CHECK (v.play.stove.flame == flame);
      MOPPE_CHECK (v.play.stove.ladles () == (frames == 8 ? 10 : 9));
      MOPPE_CHECK (v.logic.m_canteen.state == Canteen::State::empty);
    }
    auto& cabin = v.logic.m_sauna;
    cabin.heat.apply (SaunaAction::light);
    cabin.ladder = SaunaRoom::Traverse::up;
    cabin.destination = displacement (Vec3 (1, 0, 3));
    cabin.under_roof = true;
    jump ();
    MOPPE_CHECK (!cabin.climbing () && !cabin.destination && !cabin.under_roof);
    MOPPE_CHECK (cabin.heat.burning () && v.play.stove.burning ());
  }

  MOPPE_TEST (riga_guests_recognise_beds_and_share_the_hot_bench) {
    RigaVisit v;
    const auto& f = *v.sites.fukusima;
    const auto& k = *v.sites.kalna;
    CompanionSnapshot sent;
    sent.player = 5;
    sent.mode = Doing::on_foot ();
    sent.walker.emplace ();
    sent.hung = true;
    sent.hammock_load = 1.f * proportion[one];
    auto posts = f.hammock;
    posts.at = position (Vec3 (-1, 10, 14));
    sent.hammock = riga::hammock (posts, false);
    auto received = decode (encode (sent));
    MOPPE_CHECK (received.has_value ());
    auto& peer = *received;
    riga::recognise_bed (peer, v.sites, v.places.period);
    MOPPE_CHECK (peer.hammock.weave == HammockSite::Weave::merlot);
    v.around.companions = { &peer, 1 };
    v.stand (f.hammock, Vec3 (0, 0, 1));
    MOPPE_CHECK (!v.offered () ||
                 v.offered ()->verb != Affordance::Verb::visit_riga);

    // Both clients receive the other's pose after settling.
    const auto reconcile = [&] (std::uint64_t id) {
      riga::yield_seat (
        v.session, v.sites, v.places.period, v.around.companions, id);
    };
    peer.hung = false;
    v.press ();
    v.tick (60);
    peer.hung = true;
    reconcile (2);
    MOPPE_CHECK (v.camp.resting);
    reconcile (7);
    MOPPE_CHECK (!v.camp.resting);
    v.tick (90);
    peer.place_rest.kind = PlaceRest::Kind::bench;
    peer.place_rest.seat = k.bench.at;
    v.stand (k.bench);
    MOPPE_CHECK (!v.offered () ||
                 v.offered ()->verb != Affordance::Verb::visit_riga);
    peer.place_rest.seat = f.sauna.world (riga::footrest);
    v.stand (f.sauna, Vec3 (8.18f, .18f, -3.63f));
    v.press ();
    v.tick (60);
    const auto beside = [&] {
      const auto d =
        (v.camp.place_rest.seat - peer.place_rest.seat).magnitude ();
      MOPPE_CHECK (d > .56f * u::m && d < 1.4f * u::m);
    };
    beside ();
    peer.place_rest.seat = v.camp.place_rest.seat;
    reconcile (7);
    beside ();
    MOPPE_CHECK (v.camp.resting && v.play.in_hot_room);
  }

  MOPPE_TEST (riga_wheelbarrow_rolls_and_sets_down_on_a_slope) {
    RoadFixture hill ([] (float x, float) { return (10.f + .14f * x) * u::m; },
                      256.f * u::m,
                      129,
                      meters_t {},
                      50.f * u::m);
    RigaVisit v;
    const auto& k = *v.sites.kalna;
    auto& play = v.play.yard;
    const auto ground = hill.ground ();
    hill.trunks.set_trunks ({}, v.places.period);
    const auto on_ground = [&] (position_t p) {
      return ground.on_ground (plan (p));
    };
    for (int sign : { 1, -1 }) {
      const auto heading = unit_direction (Vec3 (sign, 0, 0));
      play.parked =
        RigaFrame { on_ground (position (Vec3 (44, 0, 51))), heading };
      yard::take (v.session, k, v.places.period);
      const auto start = v.session.walker ().position ();
      v.session.walker ().spawn (on_ground (start), heading);
      yard::follow (v.session, ground, k);
      const auto axle = yard::wheel (*play.parked).at;
      MOPPE_CHECK_NEAR (
        meters_value (y_of (axle) - y_of (on_ground (axle))), .195f, .002f);
      const auto lifted = y_of (yard::handles (*play.parked, play).at);
      yard::park (play);
      MOPPE_CHECK (lifted - y_of (yard::handles (*play.parked, play).at) >
                   .25f * u::m);
      const auto angle = yard::pitch (play);
      MOPPE_CHECK (sign * angle < -.10f * u::rad);
      const auto c = libm::cos (angle), s = libm::sin (angle);
      const auto stand =
        yard::wheel (*play.parked)
          .world (displacement ({},
                                (.711f * s - .195f * c) * u::m,
                                (-.711f * c - .195f * s) * u::m));
      MOPPE_CHECK (abs (y_of (stand) - y_of (on_ground (stand))) <
                   .006f * u::m);
    }
  }

  MOPPE_TEST (irrigation_parked_nozzle_and_aim_follow_the_visible_turf) {
    // A hollow beyond this triangle lowers the interpolated collision
    // field by 28 cm. The visible triangle under the hose remains flat.
    map::SurfaceGeometry turf (terrain::TerrainDomain (
      8, 8, spatial_extent_in_metres (Vec3 (128, 0, 128))));
    std::ranges::fill (spatial::get<terrain::surface_elevation> (turf),
                       terrain::surface_elevation_point (36.f * u::m));
    spatial::get<terrain::surface_elevation> (
      turf[terrain::TerrainIndex { 2, 2 }]) =
      terrain::surface_elevation_point (4.f * u::m);
    map::rebuild_geometry (turf);
    RigaVisit v;
    auto& k = v.plumb ();
    auto& tap = k.water.taps ()[0];
    v.around.surface = &turf;
    v.places.period = plan_extent (128.f * u::m, 128.f * u::m);
    tap.base.at = position (Vec3 (16.5f, 36, 16.5f));
    tap.spout = position (Vec3 (16.5f, 36.8f, 16.5f));
    const RigaFrame spot { position (Vec3 (17.31f, 35.8f, 17.01f)),
                           unit_direction (Vec3 (0, 0, 1)) };
    v.stand (spot);
    auto& water = v.play.water;
    water.fitting = 0;
    water.hose = irrigation::Place::hand;
    water.grip.forward = spot.forward;
    const auto act = [&] (irrigation::Action a) {
      return irrigation::perform (
        water, k.water, { a }, spot.at, v.places.period);
    };
    MOPPE_CHECK (act (irrigation::Action::put_down));
    irrigation_play::after (v.session, v.around, {}, .033f * u::s);
    MOPPE_CHECK (water.gesture.has_value ());
    MOPPE_CHECK_NEAR (meters_value (y_of (water.gesture->at)), 36.17f, .001f);
    irrigation_play::after (v.session, v.around, {}, 1.15f * u::s);
    MOPPE_CHECK (water.hose == irrigation::Place::ground);
    const auto at = plan (water.grip.at);
    const auto ground = mov::mesh_contact (turf, at).height;
    MOPPE_CHECK_NEAR (
      meters_value (y_of (water.grip.at) - ground), .17f, .001f);
    MOPPE_CHECK (irrigation_play::soil (k, at, v.places.period, turf) ==
                 ground);
    MOPPE_CHECK (act (irrigation::Action::pick_up));
    irrigation_play::after (v.session, v.around, {}, 1.15f * u::s);
    MOPPE_CHECK (water.armed ());
  }

  MOPPE_TEST (irrigation_trigger_latches_and_real_strides_pull_the_hose_taut) {
    RoadFixture flat ([] (float, float) { return 10.f * u::m; },
                      256.f * u::m,
                      129,
                      meters_t {},
                      40.f * u::m);
    RigaVisit v;
    const auto& post = v.plumb ().water.taps ()[0];
    auto& p = v.play.water;
    p.supply_open = true;
    p.tap_open[0] = true;
    p.hose = irrigation::Place::hand;
    v.stand (post.base, Vec3 (0, 0, .786f));
    const auto use = v.offered ();
    MOPPE_CHECK (use && use->activity == RigaAction::irrigate);
    InputFrame keys;
    const auto frame = [&] {
      constexpr auto dt = (1.f / 30.f) * u::s;
      advance_game_session (v.params,
                            v.surface,
                            v.session,
                            keys,
                            dt,
                            &flat.trunks,
                            {},
                            flat.generated.water_view (),
                            {},
                            &v.around);
      v.logic.m_total_time += dt;
      keys.use = false;
    };
    keys.use = keys.use_held = true;
    for (int i = 0; i < 50; ++i)
      frame ();
    MOPPE_CHECK (p.armed () && !p.spraying && !p.gesture);
    MOPPE_CHECK (
      !affordances (v.session, v.surface, &v.around).matching (*use));
    keys.use_held = false;
    frame ();
    keys.use = keys.use_held = true;
    keys.drive = 1.f * control_signal[one];
    keys.run = true;
    for (int i = 0; i < 270; ++i) {
      frame ();
      MOPPE_CHECK (p.spraying && p.fitting == 0);
      MOPPE_CHECK (p.paid_out <= yard_service.hose_length);
    }
    const auto d = (v.session.walker ().position () - post.spout).magnitude ();
    MOPPE_CHECK (d > 23.f * u::m && d < 24.7f * u::m);
    MOPPE_CHECK (p.paid_out == yard_service.hose_length);
    const auto shot = v.session.state ();
    teleport_to (v.session, flat.ground (), plan_position (35.f, 42.f));
    MOPPE_CHECK (!p.carrying () && !p.fitting && !p.spraying);
    MOPPE_CHECK (p.supply_open && p.tap_open[0]);
    v.session.restore (shot);
    MOPPE_CHECK (p.armed () && p.spraying && !p.nodes.empty ());
    keys.drive = -1.f * control_signal[one];
    keys.use_held = false;
    for (int i = 0; i < 82; ++i)
      frame ();
    MOPPE_CHECK (!p.spraying && p.paid_out < 23.f * u::m);
  }

  MOPPE_TEST (irrigation_pointer_offers_match_the_rack_doors_and_live_valves) {
    RigaVisit v;
    const auto& k = v.plumb ();
    auto& p = v.play.water;
    const auto verify = [&] {
      bool rack = false;
      int count = 0;
      riga::targets (
        v.session,
        v.around,
        k.plot.at,
        58.f * u::m,
        [&] (position_t target,
             position_t at,
             meters_t radius,
             const Affordance& a) {
          if (a.activity != RigaAction::irrigate)
            return;
          ++count;
          rack |= (target - k.water.rack.at).magnitude () < .03f * u::m;
          MOPPE_CHECK (radius > .10f * u::m);
          v.stand ({ .at = at });
          MOPPE_CHECK (affordances (v.session, v.surface, &v.around)
                         .matching (a)
                         .has_value ());
        });
      MOPPE_CHECK (count >= 4);
      return rack;
    };
    MOPPE_CHECK (!verify ());
    auto& door = v.play.yard.doors[yard::store];
    door.open = true;
    MOPPE_CHECK (!verify ());
    door.travel = 1.f * proportion[one];
    MOPPE_CHECK (verify ());
    p.lid_open = true;
    p.supply_open = true;
    p.water_in_tub = .51f * Irrigation::capacity;
    MOPPE_CHECK (verify ());
    p.hose = irrigation::Place::hand;
    MOPPE_CHECK (verify ());
    p.fitting = 0;
    MOPPE_CHECK (!verify ());
  }

  MOPPE_TEST (irrigation_reel_visits_the_installed_fittings) {
    RoadFixture flat ([] (float, float) { return 10.f * u::m; },
                      256.f * u::m,
                      129,
                      meters_t {},
                      40.f * u::m);
    RigaVisit v;
    v.plumb ();
    WorldPlaces places;
    places.riga = v.sites;
    MushroomPatch mushrooms;
    CaptureCameras cameras;
    const auto ground = flat.ground ();
    v.around.trunks = &flat.trunks;
    ScriptStage s { v.session, ground, v.around, places,
                    mushrooms, {},     cameras,  nullptr };
    auto& kit = places.riga_walk;
    const auto period = v.places.period;
    kit.build (v.sites,
               { .ground = ground.elevation_field (), .period = period });
    flat.trunks.set_trunks ({}, period);
    flat.trunks.append_boxes (kit.boxes);
    kit.sync (flat.trunks, 73, v.sites, v.play.yard, period);
    riga::reel::stage (s, "kalna-water");
    constexpr auto dt = (1.f / 30.f) * u::s;
    bool crouch = false, first = false, rear = false;
    FrameActors actors;
    const auto& water = v.play.water;
    for (seconds_t t {}; t < 48.f * u::s; t += dt) {
      flat.trunks.focus (v.session.walker ().position ());
      const auto input = riga::reel::play (s, "kalna-water", t, t + dt);
      advance_game_session (v.params,
                            v.surface,
                            v.session,
                            input,
                            dt,
                            &flat.trunks,
                            {},
                            flat.generated.water_view (),
                            {},
                            &s.around);
      kit.sync (flat.trunks, 73, v.sites, v.play.yard, period);
      v.logic.m_total_time += dt;
      if (!water.gesture && !water.carrying ())
        continue;
      actors.walker = on_foot_pose (v.session, t);
      const auto held = riga::handling (v.logic, v.sites, ground, actors, t);
      MOPPE_CHECK (held && held->action == RigaAction::irrigate);
      const auto& body = held->body;
      MOPPE_CHECK (std::isfinite (meters_value (y_of (body.head))));
      crouch |= t < 4.f * u::s && y_of (body.pelvis) < .48f * u::m;
      first |=
        water.spraying && water.fitting == 0 && water.paid_out > 4.f * u::m;
      rear |= water.spraying && water.fitting == 1;
    }
    MOPPE_CHECK (crouch && first && rear);
    MOPPE_CHECK (v.play.beds[0].care () == garden::Care::growing &&
                 water.washed);
    MOPPE_CHECK (water.drain_open && water.fitting == 1 && !water.carrying ());
    MOPPE_CHECK (water.water_in_tub > .001f * u::m * u::m * u::m);
  }

  MOPPE_TEST (riga_yard_reel_rolls_walks_slides_and_sits) {
    RoadFixture flat ([] (float, float) { return 10.f * u::m; },
                      256.f * u::m,
                      129,
                      meters_t {},
                      40.f * u::m);
    RigaVisit v;
    WorldPlaces places;
    places.riga = v.sites;
    MushroomPatch mushrooms;
    CaptureCameras cameras;
    const auto ground = flat.ground ();
    v.around.trunks = &flat.trunks;
    ScriptStage s { v.session, ground, v.around, places,
                    mushrooms, {},     cameras,  nullptr };
    const auto& k = *v.sites.kalna;
    auto& yard_state = v.play.yard;
    auto& kit = places.riga_walk;
    const auto period = v.places.period;
    kit.build (v.sites,
               { .ground = ground.elevation_field (), .period = period });
    flat.trunks.set_trunks ({}, period);
    flat.trunks.append_boxes (kit.boxes);
    kit.sync (flat.trunks, 73, v.sites, yard_state, period);
    riga::reel::stage (s, "kalna-yard");
    constexpr auto dt = (1.f / 30.f) * u::s;
    bool slid = false, lifted = false, inside = false;
    FrameActors actors;
    for (seconds_t t {}; t < 29.f * u::s; t += dt) {
      flat.trunks.focus (v.session.walker ().position ());
      const auto input = riga::reel::play (s, "kalna-yard", t, t + dt);
      advance_game_session (v.params,
                            v.surface,
                            v.session,
                            input,
                            dt,
                            &flat.trunks,
                            {},
                            flat.generated.water_view (),
                            {},
                            &s.around);
      yard::follow (v.session, ground, k);
      kit.sync (flat.trunks, 73, v.sites, yard_state, period);
      v.logic.m_total_time += dt;
      const auto feet = v.session.walker ().position ();
      const auto f = yard::room (k, yard::tunnel).local (feet, period);
      if (abs (x_of (f)) < .83f * u::m && abs (z_of (f)) < .52f * u::m)
        inside = true;
      if (!yard_state.pushing && !yard_state.sliding)
        continue;
      actors.walker = on_foot_pose (v.session, t);
      const auto work = riga::handling (v.logic, v.sites, ground, actors, t);
      MOPPE_CHECK (work.has_value ());
      lifted |= work->action == RigaAction::lift;
      slid |= work->action == RigaAction::slide;
      const auto& body = work->body;
      MOPPE_CHECK (std::isfinite (meters_value (y_of (body.head))));
      for (int i = 0; i < 2; ++i) {
        const auto leg = body.knee[i] - body.hip[i];
        MOPPE_CHECK (abs (leg.magnitude () - avatar_size::thigh) <
                     .006f * u::m);
      }
    }
    MOPPE_CHECK (lifted && slid && inside && v.camp.resting);
    MOPPE_CHECK (!yard_state.pushing && yard_state.parked);
    MOPPE_CHECK (
      x_of (yard::room (k, yard::store).local (yard_state.parked->at, period)) >
      5.2f * u::m);
    MOPPE_CHECK (abs (yard_state.wheel) > .05f * u::rad);
  }

  MOPPE_TEST (riga_scripted_visits_use_the_normal_buttons_and_camera) {
    RoadFixture flat ([] (float, float) { return 10.f * u::m; },
                      256.f * u::m,
                      129,
                      meters_t {},
                      40.f * u::m);
    for (std::string_view script : { "fukusima-play", "kalna-play" }) {
      RigaVisit v;
      v.plumb ();
      WorldPlaces places;
      places.riga = v.sites;
      MushroomPatch mushrooms;
      CaptureCameras cameras;
      const auto ground = flat.ground ();
      ScriptStage s { v.session, ground, v.around, places,
                      mushrooms, {},     cameras,  nullptr };
      riga::reel::stage (s, script);
      constexpr auto dt = (1.f / 30.f) * u::s;
      const bool sauna = script == "fukusima-play";
      bool watered = false, picked = false, mixed = false;
      FrameActors actors;
      for (seconds_t t {}; t < (sauna ? 32.f : 20.f) * u::s; t += dt) {
        v.logic.m_total_time += dt;
        const auto input = riga::reel::play (s, script, t, t + dt);
        advance_game_session (v.params,
                              v.surface,
                              v.session,
                              input,
                              dt,
                              &flat.trunks,
                              {},
                              flat.generated.water_view (),
                              {},
                              &s.around);
        cameras.override_camera (v.session, ground, dt);
        MOPPE_CHECK (cameras.lens (1.78f * aspect_ratio[one]).has_value ());
        actors.walker = on_foot_pose (v.session, t);
        const auto work = riga::handling (v.logic, v.sites, ground, actors, t);
        if (!work)
          continue;
        const auto& body = work->body;
        const auto reach = body.wrist[1] - body.elbow[1];
        MOPPE_CHECK (abs (reach.magnitude () - avatar_size::forearm) <
                     .004f * u::m);
        if (work->action == RigaAction::start_record)
          mixed = true;
        if (work->age < 1.24f * u::s || work->age > 1.31f * u::s)
          continue;
        if (work->action == RigaAction::water ||
            work->action == RigaAction::harvest) {
          render::DrawList draw;
          draw.clear (actors.walker->position);
          riga::props (draw, actors.walker->position, *work);
          MOPPE_CHECK (!draw.empty ());
          if (work->action == RigaAction::water)
            watered = true;
          else {
            const auto to_mouth = hand_grip (body, 1) - body.head;
            MOPPE_CHECK (to_mouth.magnitude () < .2f * u::m);
            picked = true;
          }
        }
      }
      MOPPE_CHECK (!v.camp.resting && !v.camp.guest_bed);
      if (sauna) {
        MOPPE_CHECK (v.play.stove.ladles () == 9);
        MOPPE_CHECK (mixed && v.play.playing && v.play.pit.burning ());
      } else {
        MOPPE_CHECK (v.play.beds[0].picked > play_time (17.));
        MOPPE_CHECK (watered && picked &&
                     v.play.beds[0].care () == garden::Care::water);
      }
    }
  }
}
