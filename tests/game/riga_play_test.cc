#include <moppe/game/affordances.hh>
#include <moppe/game/atmosphere.hh>
#include <moppe/game/camp.hh>
#include <moppe/game/game_session.hh>
#include <moppe/game/mushrooms.hh>
#include <moppe/game/rest_visits.hh>
#include <moppe/game/riga_fx.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/riga_reel.hh>
#include <moppe/game/riga_sites.hh>
#include <moppe/game/riga_walk.hh>
#include <moppe/game/surroundings.hh>
#include <moppe/game/way_back.hh>
#include <moppe/map/surface.hh>

#include <tests/game/road_fixture.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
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
      }

      void stand (const RigaFrame& frame, Vec3 offset = {}) {
        session.walker ().spawn (frame.world (displacement (offset)),
                                 frame.forward);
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

  MOPPE_TEST (riga_kalna_tomatoes_ripen_while_the_gardener_naps) {
    RigaVisit v;
    const auto& k = *v.sites.kalna;
    v.stand (k.beds, Vec3 (.9f, 0, 0));
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::water);
    v.press ();
    MOPPE_CHECK (v.play.beds[0].watered);
    MOPPE_CHECK (v.offered () && v.offered ()->refused);
    v.stand (k.hammock);
    v.press ();
    v.tick (270);
    v.press ();
    v.tick (90);
    v.stand (k.beds);
    MOPPE_CHECK (v.offered () && v.offered ()->activity == RigaAction::harvest);
    v.press ();
    MOPPE_CHECK (!v.play.beds[0].watered &&
                 v.play.beds[0].ripe < .2f * proportion[one]);
    MOPPE_CHECK (v.play.beds[1].ripe == 1.f * proportion[one]);
    v.logic.m_weather.rain = 1.f * scale_factor[one];
    v.tick (60);
    MOPPE_CHECK (v.play.beds[0].watered);
    v.stand (k.bench, Vec3 (.9f, 0, 0));
    v.press ();
    MOPPE_CHECK (v.camp.resting &&
                 v.camp.place_rest.kind == PlaceRest::Kind::bench);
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
                     MOPPE_CHECK ((target - feet).magnitude () < 3.f * u::m);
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
    MOPPE_CHECK (includes (RigaAction::sit));
    for (const auto& [stance, expected] : offered) {
      v.stand ({ .at = stance });
      const auto here = affordances (v.session, v.surface, &v.around);
      MOPPE_CHECK (here.matching (expected).has_value ());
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

  MOPPE_TEST (riga_scripted_visits_use_the_normal_buttons_and_camera) {
    RoadFixture flat ([] (float, float) { return 10.f * u::m; },
                      256.f * u::m,
                      129,
                      meters_t {},
                      40.f * u::m);
    for (std::string_view script : { "fukusima-play", "kalna-play" }) {
      RigaVisit v;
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
        MOPPE_CHECK (watered && picked && !v.play.beds[0].watered);
      }
    }
  }
}
