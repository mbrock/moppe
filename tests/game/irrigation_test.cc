#include <moppe/game/hud.hh>
#include <moppe/mov/trunk_field.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/atmosphere.hh>
#include <moppe/shared/avatar.hh>
#include <moppe/shared/irrigation_audio.hh>
#include <moppe/shared/irrigation_detail.hh>
#include <moppe/spatial/geometry.hh>

#include <tests/recording_renderer.hh>
#include <tests/test.hh>

#include <algorithm>
#include <cmath>

#ifdef MOPPE_PROFILE_ALLOCATIONS
#include <nxtrt/alloc_trace.hpp>
#endif

namespace moppe::test {
  namespace {
    using namespace game;
    namespace flow = game::irrigation;
    using Valve = flow::Action;
    constexpr auto water_litre = flow::detail::litre;

    struct WaterVisit {
      Irrigation p;
      Waterworks w { 3, yard_service };
      position_t feet {};
      direction_t heading = unit_direction (Vec3 (0, 0, 1));
      flow::Input input;
      plan_extent_t period {};
      cubic_meters_t received {}, bed {};
      bool raised = false;
      int hz = 60;

      WaterVisit (RigaFrame site = {}) {
        const auto place = [&] (Vec3 d) {
          return RigaFrame { site.world (displacement (d)), site.forward };
        };
        w.well = place ({ 0, 0, 9 });
        w.valve = place ({ 0, -.29f, 9 }).at;
        w.rack = place ({ 4, 1.395f, 12 });
        w.taps ()[0].base = site;
        w.taps ()[1].base = place ({ -4, 0, -12 });
        w.taps ()[2].base = place ({ 5, 0, -9 });
        for (auto& tap : w.taps ()) {
          tap.spout = tap.base.world (displacement (Vec3 (0, .88f, .25f)));
          tap.handle = tap.base.world (displacement (Vec3 (0, 1.f, .09f)));
        }
        w.taps ()[2].spout = place ({ 5, 1.363f, -8.526f }).at;
        w.taps ()[2].handle = place ({ 5, 1.471f, -8.878f }).at;
        w.basin = place ({ 5, 1.062f, -8.466f });
      }

      bool soil (plan_position_t at) const {
        return abs (x_of (at) - 1.f * u::m) < .57f * u::m &&
               abs (z_of (at) - 7.f * u::m) < .41f * u::m;
      }

      void tick (int count, const mov::TrunkField* walls = nullptr) {
        const auto ground = [&] (plan_position_t x) {
          return (raised && soil (x) ? .49f : 0.f) * u::m;
        };
        const auto wet = [&] (position_t x, cubic_meters_t amount) {
          received += amount;
          if (soil (plan (x)) && y_of (x) == ground (plan (x)))
            bed += amount;
        };
        for (int i = 0; i < count; ++i)
          flow::step (p,
                      w,
                      feet,
                      heading,
                      input,
                      (1.f / hz) * u::s,
                      ground,
                      wet,
                      period,
                      walls);
      }

      flow::Target target (Valve action, unsigned tap = 0) {
        const flow::Control c { action, tap };
        for (const auto& t : flow::targets (p, w))
          if (t.control == c)
            return t;
        MOPPE_CHECK (false);
        return {};
      }

      void use (Valve action, unsigned tap = 0) {
        const flow::Control c { action, tap };
        if (action != Valve::put_down)
          feet = target (action, tap).stand;
        const auto list = flow::offers (p, w, feet, period);
        MOPPE_CHECK (std::ranges::find (list, c) != list.end ());
        MOPPE_CHECK (flow::perform (p, w, c, feet, period));
        MOPPE_CHECK (!flow::perform (p, w, c, feet, period));
        for (int i = 0; p.gesture && i < hz * 4; ++i)
          tick (1);
        MOPPE_CHECK (!p.gesture);
      }

      void supply () {
        use (Valve::raise_lid);
        use (Valve::supply_on);
        use (Valve::lower_lid);
      }

      void connect (unsigned tap = 0) {
        use (Valve::take_coil);
        use (Valve::connect, tap);
        use (Valve::tap_on, tap);
      }
    };
  }

  MOPPE_TEST (irrigation_empty_property_has_no_phantom_equipment) {
    Waterworks home;
    Irrigation p;
    MOPPE_CHECK (!home.installed () && home.taps ().empty ());
    MOPPE_CHECK (flow::targets (p, home).empty ());
    MOPPE_CHECK (!flow::perform (p, home, { Valve::take_coil }, {}));
    render::DrawList dl;
    flow::draw (dl, p, home, {});
    flow::draw (dl, p, home, {}, {}, true);
    MOPPE_CHECK (dl.empty ());
  }

  MOPPE_TEST (irrigation_standalone_posts_keep_all_four_streams_separate) {
    using u::m;
    std::array<SiteFrame, 4> posts;
    for (unsigned i = 0; i < posts.size (); ++i) {
      auto x = (int (i) - 2) * 4.f * m;
      posts[i].at = at_height (plan_position (x, meters_t {}), {});
      posts[i].forward = spatial::bearing (i * 90.f * u::deg);
    }
    for (auto length : { 5.f * m, 12.f * m, 50.f * m }) {
      WaterVisit v;
      v.w = hose_posts (posts, length);
      auto& p = v.p;
      MOPPE_CHECK (!v.w.service.sink && !v.w.service.street_main);
      MOPPE_CHECK (v.w.taps ().size () == posts.size ());
      MOPPE_CHECK (flow::targets (p, v.w).size () == posts.size () + 1);
      const auto rack = v.target (Valve::take_coil);
      MOPPE_CHECK (!flow::perform (p, v.w, { Valve::raise_lid }, rack.stand));
      v.connect (2);
      MOPPE_CHECK (p.fitting == 2 && p.supply_open);
      MOPPE_CHECK (flow::hint (p, v.w.service).find ("Wash") ==
                   std::string::npos);
      v.input.spray = true;
      for (unsigned i : { 0u, 1u, 3u }) {
        auto control = v.target (Valve::tap_on, i).control;
        MOPPE_CHECK (flow::Control::decode (control.id ()) == control);
        // Open the other outlets without walking the short hose away.
        p.tap_open[i] = true;
      }
      v.tick (35);
      std::array<bool, flow::drain_stream + 1> seen {};
      for (const auto& drop : p.drops)
        seen.at (drop.source) = true;
      MOPPE_CHECK (seen[0] && seen[1] && !seen[2] && seen[3]);
      MOPPE_CHECK (seen[flow::nozzle_stream] && !seen[flow::drain_stream]);
      render::DrawList dl;
      flow::draw (dl, p, v.w, v.feet);
      MOPPE_CHECK (!dl.empty ());
      v.feet =
        v.w.taps ()[2].base.world (displacement ({}, {}, v.w.service.reach ()));
      v.tick (120);
      MOPPE_CHECK (p.armed () && p.paid_out == length);
      MOPPE_CHECK (p.water_in_tub == cubic_meters_t {});
      MOPPE_CHECK (v.received > water_litre);
      v.feet =
        v.w.taps ()[2].base.world (displacement ({}, {}, length + 2.f * m));
      v.tick (2);
      MOPPE_CHECK (!p.carrying () && !p.spraying);
    }
  }

  MOPPE_TEST (irrigation_state_checks_lid_rack_pressure_and_reach) {
    WaterVisit v;
    auto& p = v.p;
    const auto at = v.target (Valve::take_coil).stand;
    MOPPE_CHECK (!flow::offer (p, v.w, at, {}, false));
    MOPPE_CHECK (!flow::perform (p, v.w, { Valve::take_coil }, at, {}, false));
    MOPPE_CHECK (!flow::perform (p, v.w, { Valve::take_coil }, v.feet));
    v.feet = v.target (Valve::raise_lid).stand;
    MOPPE_CHECK (!flow::perform (p, v.w, { Valve::supply_on }, v.feet));
    const auto open = flow::offer (p, v.w, v.feet);
    MOPPE_CHECK (open && open->action == Valve::raise_lid);
    MOPPE_CHECK (flow::perform (p, v.w, *open, v.feet));
    v.tick (11);
    MOPPE_CHECK (p.gesture && !p.lid_open);
    v.tick (70);
    MOPPE_CHECK (p.lid_open && p.lid == flow::detail::full);
    MOPPE_CHECK (!flow::perform (p, v.w, *open, v.feet));
    v.use (Valve::tap_on);
    v.tick (60);
    MOPPE_CHECK (!p.supply_open && v.received == cubic_meters_t {});
    v.use (Valve::supply_on);
    v.use (Valve::lower_lid);
    v.tick (120);
    MOPPE_CHECK (p.supply_open && !p.lid_open);
    MOPPE_CHECK (v.received > water_litre && !p.patches.empty ());
    v.use (Valve::raise_lid);
    v.use (Valve::supply_off);
    v.tick (60);
    MOPPE_CHECK (p.drops.empty ());
    const auto received = v.received;
    v.tick (120);
    MOPPE_CHECK (v.received == received);
  }

  MOPPE_TEST (irrigation_sink_fills_washes_spills_and_drains) {
    WaterVisit v;
    auto& p = v.p;
    v.supply ();
    v.use (Valve::tap_on, 2);
    v.tick (4 * v.hz);
    MOPPE_CHECK (p.water_in_tub > 1.75f * water_litre);
    MOPPE_CHECK (v.received == cubic_meters_t {});
    MOPPE_CHECK (!flow::perform (p, v.w, { Valve::connect, 2 }, v.feet));
    v.use (Valve::wash);
    MOPPE_CHECK (p.washed);
    v.tick (96 * v.hz);
    MOPPE_CHECK (p.water_in_tub == Irrigation::capacity);
    MOPPE_CHECK (v.received > water_litre);
    v.use (Valve::tap_off, 2);
    const auto spill = v.received;
    v.use (Valve::drain);
    v.tick (2 * v.hz);
    v.use (Valve::plug);
    const auto remaining = p.water_in_tub;
    MOPPE_CHECK (remaining + water_litre < Irrigation::capacity);
    v.tick (3 * v.hz);
    MOPPE_CHECK (remaining == p.water_in_tub);
    v.use (Valve::drain);
    v.tick (52 * v.hz);
    MOPPE_CHECK (p.water_in_tub == cubic_meters_t {});
    MOPPE_CHECK (abs (v.received - spill - Irrigation::capacity) <
                 .01f * water_litre);
  }

  MOPPE_TEST (irrigation_connected_hose_sprays_beds_in_flight) {
    for (const int hz : { 24, 30, 60, 120 }) {
      WaterVisit v;
      v.hz = hz;
      auto& p = v.p;
      v.raised = true;
      v.connect ();
      MOPPE_CHECK (p.armed () && p.fitting == 0);
      v.input = { .aim = position (Vec3 (1, .49f, 7)), .spray = true };
      v.tick (hz);
      MOPPE_CHECK (!p.spraying && p.drops.empty ());
      v.use (Valve::put_down);
      MOPPE_CHECK (!p.carrying () && p.fitting == 0);
      v.supply ();
      MOPPE_CHECK (!p.spraying && p.drops.empty ());
      v.use (Valve::pick_up);
      v.tick (hz / 4);
      MOPPE_CHECK (p.spraying && !p.drops.empty () &&
                   v.bed == cubic_meters_t {});
      v.tick (hz * 2);
      MOPPE_CHECK (v.bed > .36f * water_litre);
      v.input.spray = false;
      const auto inflight = v.received;
      v.tick (hz);
      MOPPE_CHECK (v.received > inflight && !p.spraying && p.drops.empty ());
      MOPPE_CHECK (abs (v.received - .72f * water_litre) < .021f * water_litre);
      MOPPE_CHECK (v.bed > .83f * v.received);
      MOPPE_CHECK (!p.patches.empty () && p.patches.size () < 112);
    }
  }

  MOPPE_TEST (irrigation_payout_second_tap_and_disconnect) {
    WaterVisit v;
    auto& p = v.p;
    v.supply ();
    v.connect (1);
    MOPPE_CHECK (p.fitting == 1 && p.nodes.size () > 32);
    const auto short_hose = p.paid_out;
    v.feet = v.w.taps ()[1].base.world (displacement (Vec3 (0, 0, 23.97f)));
    v.tick (120);
    MOPPE_CHECK (p.paid_out > short_hose + 18.f * u::m);
    MOPPE_CHECK (p.paid_out <= yard_service.hose_length);
    const auto anchor = flow::detail::anchor (p, v.w);
    const auto end = spatial::moved (anchor, p.nodes.back ().offset);
    MOPPE_CHECK ((end - flow::detail::tail (p)).magnitude () < .004f * u::m);
    meters_t length {};
    for (std::size_t i = 1; i < p.nodes.size (); ++i) {
      const auto& d = p.nodes[i].offset;
      length += (d - p.nodes[i - 1].offset).magnitude ();
      MOPPE_CHECK (y_of (anchor) + y_of (d) >= meters_t {});
    }
    MOPPE_CHECK (length < 25.25f * u::m && length > 23.f * u::m);
    v.input.spray = true;
    v.tick (8);
    MOPPE_CHECK (p.spraying);
    v.use (Valve::tap_off, 1);
    MOPPE_CHECK (!p.spraying);
    v.use (Valve::disconnect, 1);
    MOPPE_CHECK (!p.armed () && p.carrying () && p.nodes.empty ());
    v.use (Valve::connect, 0);
    MOPPE_CHECK (p.fitting == 0 && !p.spraying);
    v.use (Valve::disconnect, 0);
    v.use (Valve::stow);
    MOPPE_CHECK (!p.carrying () && p.hose == flow::Place::rack);
  }

  MOPPE_TEST (irrigation_supply_and_hose_cannot_be_operated_remotely) {
    WaterVisit v;
    auto& p = v.p;
    v.feet = v.target (Valve::raise_lid).stand;
    MOPPE_CHECK (flow::perform (p, v.w, { Valve::raise_lid }, v.feet));
    v.tick (13);
    MOPPE_CHECK (p.gesture && !p.lid_open);
    v.feet = position (Vec3 (8, 0, 9));
    v.tick (40);
    MOPPE_CHECK (!p.gesture && !p.lid_open);
    v.supply ();
    v.connect ();
    v.input.spray = true;
    v.tick (25);
    const auto at = p.grip.at;
    v.feet = position (Vec3 (98, 0, 97));
    v.tick (1);
    MOPPE_CHECK (!p.spraying && !p.carrying () && p.fitting == 0);
    MOPPE_CHECK (plan (p.grip.at) == plan (at));
    MOPPE_CHECK (!flow::perform (p, v.w, { Valve::pick_up }, v.feet));
    MOPPE_CHECK (!flow::perform (p, v.w, { Valve::disconnect }, v.feet));
    v.use (Valve::pick_up);
    v.use (Valve::disconnect);
    // The trigger comes away with the gun. An open fitting now
    // discharges at the post, even after the coil has been stored.
    v.use (Valve::stow);
    const auto received = v.received;
    v.tick (60);
    MOPPE_CHECK (v.received > received + .39f * water_litre);
    v.use (Valve::tap_off);
    v.tick (v.hz * 85);
    MOPPE_CHECK (p.patches.empty () && p.splashes.empty () && p.drops.empty ());
  }

  MOPPE_TEST (irrigation_walls_stop_the_spray_before_it_reaches_the_bed) {
    WaterVisit v;
    v.raised = true;
    v.supply ();
    v.connect ();
    v.input = { .aim = position (Vec3 (1, .49f, 7)), .spray = true };
    mov::TrunkField walls;
    walls.set_trunks ({}, {});
    const std::array wall { mov::SolidBox {
      .center = position (Vec3 (1, 1.4f, 4)),
      .half_extents = spatial_extent_in_metres (Vec3 (3, 1.4f, .05f)) } };
    walls.append_boxes (wall);
    walls.focus (v.feet);
    v.tick (2 * v.hz, &walls);
    MOPPE_CHECK (v.p.spraying && !v.p.splashes.empty ());
    MOPPE_CHECK (v.bed == cubic_meters_t {});
    for (const auto& hit : v.p.splashes)
      MOPPE_CHECK (z_of (hit.at) < 4.f * u::m);
    v.tick (2 * v.hz);
    MOPPE_CHECK (v.bed > .36f * water_litre);
  }

  MOPPE_TEST (irrigation_listen_localises_fittings_and_nozzle) {
    WaterVisit v;
    const auto& p = v.p;
    const auto snapshot = [&] {
      Soundscape scene;
      const auto source = [&] (position_t at, meters_t reach) {
        return Sound {
          (1.f - std::clamp (scalar_value ((at - v.feet).magnitude () / reach),
                             0.f,
                             1.f)) *
            proportion[one],
          .31f * control_signal[one]
        };
      };
      flow::listen (scene, p, v.w, source);
      return scene;
    };
    v.supply ();
    v.use (Valve::tap_on, 2);
    v.tick (120);
    const auto tub = snapshot ().watering;
    MOPPE_CHECK (tub.tap.gain > .5f * proportion[one]);
    MOPPE_CHECK (tub.basin > proportion_t {} &&
                 tub.splash.gain > proportion_t {});
    v.connect ();
    v.input.spray = true;
    v.tick (120);
    const auto jet = snapshot ().watering;
    MOPPE_CHECK (jet.tap.gain == proportion_t {});
    MOPPE_CHECK (jet.nozzle.gain > .5f * proportion[one]);
    MOPPE_CHECK (jet.nozzle.pan == .31f * control_signal[one]);
    v.feet = position (Vec3 (-42, 0, -39));
    const auto quiet = snapshot ().watering;
    MOPPE_CHECK (quiet.nozzle.gain == proportion_t {} &&
                 quiet.tap.gain == proportion_t {} &&
                 quiet.splash.gain == proportion_t {});
  }

  MOPPE_TEST (irrigation_hud_clicks_are_bound_to_live_fittings) {
    RecordingRenderer renderer;
    Hud hud;
    hud.load (renderer);
    const auto width = 854.f * u::pt;
    const auto height = 480.f * u::pt;
    HudState state;
    state.frame_time = .09f * u::s;
    state.on_foot = true;
    const auto action = [] (Button button, unsigned id) {
      return Affordance { .verb = Affordance::Verb::visit_riga,
                          .button = button,
                          .object = id,
                          .activity = RigaAction::irrigate };
    };
    state.prompt_key = Button::mount;
    state.prompt_keyed = "Close the tap";
    state.prompt_act = action (Button::mount, 4);
    state.button_offer_count = 3;
    state.button_offers[0] = { Button::use,
                               "Hold or drag to spray",
                               action (Button::use, 255) };
    state.button_offers[1] = { Button::hammock,
                               "Disconnect",
                               action (Button::hammock, 9) };
    state.button_offers[2] = { Button::fire,
                               "Set down",
                               action (Button::fire, 12) };
    const auto draw = [&] {
      render::DrawList dl;
      render::TextList text;
      hud.draw (dl, text, state, width, height);
    };
    draw ();
    draw ();
    MOPPE_CHECK (hud.prompt_hit () && hud.prompt_hit ()->action);
    std::array<bool, 3> hit {};
    for (int y = 392; y < 480; y += 3)
      for (int x = 70; x < 820; x += 3) {
        const auto row = hud.prompt_hit (x * u::pt, y * u::pt);
        if (row && row->action)
          for (int i = 0; i < 3; ++i)
            hit[i] |= row->action->same_offer (*state.button_offers[i].action);
      }
    MOPPE_CHECK (hit[0] && hit[1] && hit[2]);
    state.button_offer_count = 0;
    state.prompt_act.reset ();
    state.prompt_keyed = nullptr;
    draw ();
    for (int y = 392; y < 480; y += 3)
      for (int x = 70; x < 820; x += 3) {
        const auto row = hud.prompt_hit (x * u::pt, y * u::pt);
        MOPPE_CHECK (!row || !row->action);
      }
  }

  MOPPE_TEST (irrigation_reading_controls_needs_no_heap) {
    WaterVisit v;
    const auto at = v.target (Valve::raise_lid).stand;
    v.use (Valve::raise_lid);
    v.use (Valve::take_coil);
#ifdef MOPPE_PROFILE_ALLOCATIONS
    const auto before = nxtrt::alloc_trace::snapshot ();
#endif
    // Valve and lid share a stance, and putting the hose down stays last.
    const auto offers = flow::offers (v.p, v.w, at, v.period);
    const auto top = flow::offer (v.p, v.w, at, v.period);
    MOPPE_CHECK (offers.size () == 3 && top == offers.front ());
    MOPPE_CHECK (top->action == Valve::supply_on);
    MOPPE_CHECK (offers[1].action == Valve::lower_lid);
    MOPPE_CHECK (offers[2].action == Valve::put_down);
#ifdef MOPPE_PROFILE_ALLOCATIONS
    MOPPE_CHECK (nxtrt::alloc_trace::snapshot ().calls == before.calls);
#endif
  }

  MOPPE_TEST (irrigation_draws_a_warm_hose_without_allocating) {
    WaterVisit v;
    v.supply ();
    render::DrawList dl;
    for (bool connected : { false, true }) {
      if (connected)
        v.connect ();
      auto draw = [&] {
        dl.clear (v.feet);
        flow::draw (dl, v.p, v.w, v.feet, v.period, false);
      };
      draw ();
      MOPPE_CHECK (!dl.empty ());
      draw ();
#ifdef MOPPE_PROFILE_ALLOCATIONS
      const auto warm = nxtrt::alloc_trace::snapshot ();
#endif
      for (int i = 0; i < 3; ++i)
        draw ();
#ifdef MOPPE_PROFILE_ALLOCATIONS
      MOPPE_CHECK (nxtrt::alloc_trace::snapshot ().calls == warm.calls);
#endif
    }
  }

  MOPPE_TEST (irrigation_across_seam_pose_and_draw) {
    WaterVisit v ({ position (Vec3 (79999.75f, 0, 40965.f)),
                    unit_direction (Vec3 (1, 0, 0)) });
    v.period = plan_extent (80000.f * u::m, 80000.f * u::m);
    v.supply ();
    v.connect ();
    v.heading = v.w.taps ()[0].base.forward;
    v.feet = position (Vec3 (3, 0, 40965.f));
    v.input = { .aim = position (Vec3 (8, 0, 40966.f)), .spray = true };
    v.tick (50);
    auto& p = v.p;
    MOPPE_CHECK (p.spraying && p.paid_out < 7.f * u::m);
    const WalkerPose walker { .position = v.feet, .heading = v.heading };
    auto body = pose_avatar (WalkerPose { .heading = v.heading }, {}, false);
    flow::pose (body, walker, p, v.w, v.period);
    const auto hand = hand_grip (body, 1);
    const auto position = terrain::nearest_image (p.grip.at, v.feet, v.period);
    MOPPE_CHECK (
      (flow::detail::delta (position, v.feet) - flow::detail::delta (hand, {}))
        .magnitude () < .035f * u::m);
    for (bool shadow : { true, false }) {
      render::DrawList dl;
      dl.clear (v.feet);
      flow::draw (dl, p, v.w, v.feet, v.period, shadow);
      MOPPE_CHECK (!dl.empty ());
      for (const auto& a : dl.vertices ()) {
        MOPPE_CHECK (std::abs (a.px) + std::abs (a.py) + std::abs (a.pz) <
                     60.f);
        MOPPE_CHECK (std::isfinite (a.nx + a.ny + a.nz));
      }
    }
    flow::leave (p);
    MOPPE_CHECK (!p.carrying () && !p.fitting && !p.spraying);
    MOPPE_CHECK (p.supply_open);
  }

  MOPPE_TEST (irrigation_sounds_follow_the_jet_and_landings) {
    game::Atmosphere film, speakers, quiet;
    game::Soundscape source;
    std::array<platform::Audio::Stereo, 1600> a {}, b {}, c {};
    const auto block = [&] {
      film.listen (source);
      speakers.listen (source);
      quiet.listen ({});
      film.mix (a);
      speakers.mix (std::span (b).first (397));
      speakers.mix (std::span (b).subspan (397));
      quiet.mix (c);
      MOPPE_CHECK (a == b);
      std::array<magnitude_t, 2> energy {};
      for (std::size_t n = 0; n < a.size (); ++n)
        for (int i = 0; i < 2; ++i) {
          MOPPE_CHECK (std::abs (a[n][i]) < 1.f);
          const auto sample = a[n][i] - c[n][i];
          energy[i] += sample * sample * one;
        }
      return energy;
    };
    MOPPE_CHECK (block ()[0] == magnitude_t {});
    auto& w = source.watering;
    w.nozzle = { 1.f * proportion[one], -.95f * control_signal[one] };
    for (int i = 0; i < 8; ++i)
      block ();
    const auto spray = block ();
    MOPPE_CHECK (spray[0] > .01f * one && spray[0] > 4.f * spray[1]);
    w.nozzle = {};
    w.tap = { .85f * proportion[one], .91f * control_signal[one] };
    w.splash = w.tap;
    w.basin = .69f * proportion[one];
    for (int i = 0; i < 20; ++i)
      block ();
    const auto flow = block ();
    MOPPE_CHECK (flow[1] > .01f * one && flow[1] > 4.f * flow[0]);
    w = {};
    for (int i = 0; i < 22; ++i)
      block ();
    MOPPE_CHECK (block ()[0] == magnitude_t {} && a == c);
  }
}
