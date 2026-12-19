#include <moppe/game/frame_view.hh>
#include <moppe/render/draw.hh>
#include <moppe/shared/riga_sites.hh>
#include <moppe/shared/sand_play_detail.hh>

#include <tests/test.hh>

#include <algorithm>
#include <cmath>

namespace moppe::test {
  namespace {
    using namespace game;
    namespace tray = game::sand::detail;
    constexpr auto litre = tray::litre;

    cubic_meters_f64_t volume (const SandPlay& p) {
      cubic_meters_f64_t result = p.bucket.load + p.spoon.load;
      for (const auto& g : p.falling)
        result += g.volume;
      for (const auto& h : p.depth)
        result += h * tray::cell * tray::cell;
      return result;
    }

    struct SandVisit {
      SandPlay p;
      points_t width = 1280.f * u::pt;
      points_t height = 720.f * u::pt;

      SandVisit () {
        sand::begin (p);
      }

      void point (plan_position_t at, meters_t y = tray::datum) {
        const auto [x, z] = tray::project (at, y, width, height);
        sand::pointer (p, x, z, width, height);
      }

      void tick (int count) {
        for (int i = 0; i < count; ++i)
          sand::step (p, (1.f / 60) * u::s);
      }

      void scoop () {
        point (p.spoon.at);
        sand::button (p, true, true);
        point (plan_position (-.072f, -.06f));
        tick (36);
        MOPPE_CHECK (p.held == SandTool::spoon && p.lifted);
        MOPPE_CHECK (p.spoon.load > .81f * litre);
      }
    };
  }

  MOPPE_TEST (sand_only_a_moving_spoon_excavates) {
    SandVisit visit;
    auto& p = visit.p;
    const auto fresh = p.depth;
    visit.point (plan_position (.62f, .29f));
    sand::button (p, true, true);
    visit.tick (24);
    MOPPE_CHECK (p.held == SandTool::none && p.depth == fresh);
    sand::button (p, true, false);
    visit.point (p.spoon.at - plan_displacement (.27f * u::m, {}),
                 p.spoon.height + .08f * u::m);
    sand::button (p, true, true);
    visit.tick (46);
    MOPPE_CHECK (p.held == SandTool::spoon && p.depth == fresh);
    visit.point (p.cursor + plan_displacement (.08f * u::m, {}));
    visit.tick (5);
    MOPPE_CHECK (p.spoon.load > .23f * litre);
    MOPPE_CHECK (p.spoon.load < .4f * litre);
    MOPPE_CHECK (p.depth != fresh);
    visit.tick (44);
    MOPPE_CHECK (p.lifted && p.spoon.height > .48f * u::m);
    sand::scroll (p, 2.f * wheel_travel[one]);
    visit.tick (12);
    MOPPE_CHECK (p.spoon.height > .6f * u::m);
    MOPPE_CHECK (p.bucket.load == cubic_meters_t {});
  }

  MOPPE_TEST (sand_pouring_on_the_ground_leaves_a_mound) {
    SandVisit v;
    auto& p = v.p;
    const auto start = volume (p);
    const auto pit = plan_position (-.263f, -.06f);
    const auto pile = plan_position (.292f, .544f);
    const auto high = tray::level (p, pit);
    const auto low = tray::level (p, pile);
    v.scoop ();
    MOPPE_CHECK (tray::level (p, pit) < high - .018f * u::m);
    v.point (pile - plan_displacement (.05f * u::m, {}));
    v.tick (32);
    sand::button (p, true, false);
    v.tick (20);
    MOPPE_CHECK (!p.falling.empty ());
    v.tick (95);
    MOPPE_CHECK (p.falling.empty () && p.held == SandTool::none);
    MOPPE_CHECK (tray::level (p, pile) > low + .025f * u::m);
    MOPPE_CHECK (p.bucket.load == cubic_meters_t {});
    MOPPE_CHECK (abs (volume (p) - start) < .00025f * litre);
    const auto after = p.depth;
    sand::end (p);
    v.tick (300);
    sand::begin (p);
    MOPPE_CHECK (p.depth == after);
  }

  MOPPE_TEST (sand_fast_handle_drag_to_the_visible_rim) {
    // Both events can arrive before a physics tick. Aiming at the
    // projected rim must still hit when the grab was on the handle.
    for (const auto grip : { -.29f * u::m, .04f * u::m }) {
      SandVisit v;
      auto& p = v.p;
      v.point (p.spoon.at + plan_displacement (grip, {}),
               p.spoon.height - .26f * grip);
      sand::button (p, true, true);
      v.point (p.bucket.at, p.bucket.height + tray::rim);
      sand::button (p, true, false);
      v.point (plan_position (-.6f, .5f));
      v.tick (120);
      MOPPE_CHECK (p.held == SandTool::none);
      MOPPE_CHECK (p.bucket.load > .81f * litre);
    }
  }

  MOPPE_TEST (sand_lifted_spoon_can_fill_the_pail_in_a_corner) {
    SandVisit v;
    auto& p = v.p;
    v.point (p.bucket.at);
    sand::button (p, true, true);
    v.point (plan_position (-.9f, .8f));
    v.tick (65);
    sand::button (p, true, false);
    v.tick (60);
    MOPPE_CHECK (x_of (p.bucket.at) < -.8f * u::m);
    v.scoop ();
    v.point (p.bucket.at, p.bucket.height + tray::rim);
    v.tick (45);
    sand::button (p, true, false);
    v.tick (100);
    MOPPE_CHECK (p.held == SandTool::none && p.bucket.load > .81f * litre);
    MOPPE_CHECK (x_of (p.spoon.at) - tray::grip_end > -tray::half_x);
  }

  MOPPE_TEST (sand_drag_release_and_bucket_tip_conserve_volume) {
    for (int rate : { 24, 60, 120 }) {
      SandVisit v;
      auto& p = v.p;
      if (rate == 24)
        std::swap (v.width, v.height);
      const auto start = volume (p);
      const auto bucket_home = p.bucket.at;
      bool falling = false, lifted = false, tipped = false;
      for (int i = 1; i <= 14 * rate; ++i) {
        const auto dt = (1.f / rate) * u::s;
        sand::demo (p, i * dt, v.width, v.height);
        sand::step (p, dt);
        falling |= p.falling.size () > 12;
        lifted |= p.bucket.height > .39f * u::m;
        tipped |= p.bucket.tip > 1.8f * u::rad;
        if (i == 4 * rate)
          MOPPE_CHECK (p.bucket.load > .80f * litre);
        if (i == 8 * rate)
          MOPPE_CHECK (p.bucket.load > 1.61f * litre);
        MOPPE_CHECK (p.spoon.load >= cubic_meters_t {});
        MOPPE_CHECK (p.spoon.load < tray::scoop + .00001f * litre);
        MOPPE_CHECK (p.bucket.load <= tray::capacity);
      }
      MOPPE_CHECK (falling && lifted && tipped);
      MOPPE_CHECK (p.bucket.load == cubic_meters_t {} && p.falling.empty ());
      MOPPE_CHECK (length (p.bucket.at - bucket_home) > .3f * u::m);
      MOPPE_CHECK (abs (volume (p) - start) < .00025f * litre);
      MOPPE_CHECK (*std::ranges::min_element (p.depth) >= tray::base);
    }
  }

  MOPPE_TEST (sand_full_bucket_overflows_and_exit_releases_the_hand) {
    SandVisit v;
    auto& p = v.p;
    p.bucket.load = tray::capacity - .12f * litre;
    const auto start = volume (p);
    v.scoop ();
    v.point (p.bucket.at - plan_displacement (.05f * u::m, {}));
    v.tick (36);
    sand::end (p);
    v.tick (120);
    MOPPE_CHECK (!p.active && !p.primary && !p.secondary);
    MOPPE_CHECK (p.falling.empty () && p.held == SandTool::none);
    MOPPE_CHECK (p.bucket.load == tray::capacity);
    MOPPE_CHECK (abs (volume (p) - start) < .00025f * litre);
    sand::begin (p);
    v.point (p.bucket.at);
    sand::button (p, false, true);
    v.tick (42);
    MOPPE_CHECK (p.held == SandTool::bucket && p.bucket.tip > 1.8f * u::rad);
    sand::button (p, false, false);
    v.tick (84);
    MOPPE_CHECK (p.bucket.load > .2f * litre);
    MOPPE_CHECK (p.bucket.load < .94f * tray::capacity);
    MOPPE_CHECK (p.held == SandTool::none);
    MOPPE_CHECK (abs (volume (p) - start) < .00025f * litre);
  }

  MOPPE_TEST (sand_mouse_agrees_with_a_rotated_distant_tray) {
    SandVisit v;
    KalnaSite site;
    site.sand = { position (Vec3 (61749, 18, 71640)),
                  unit_direction (Vec3 (-.6f, 0, .8f)) };
    const auto f = sand::frame (site);
    const auto eye =
      sand::camera (site, quantity_cast<aspect_ratio> (v.width / v.height));
    for (const auto& tool : { v.p.spoon, v.p.bucket }) {
      const auto shape =
        f.world (displacement (x_of (tool.at), tool.height, z_of (tool.at)));
      const auto view = eye.view.transform_point (position_value (shape));
      const auto focal =
        .5f * v.height /
        std::tan (.5f * eye.field_of_view.numerical_value_in (u::rad));
      const auto x = v.width * .5f - focal * (view[0] / view[2]);
      const auto y = v.height * .5f + focal * (view[1] / view[2]);
      sand::pointer (v.p, x, y, v.width, v.height);
      MOPPE_CHECK (
        tray::hover (v.p) ==
        (tool.at == v.p.spoon.at ? SandTool::spoon : SandTool::bucket));
    }
    render::DrawList dl;
    const auto period = plan_extent (80000.f * u::m, 80000.f * u::m);
    dl.clear (eye.position);
    sand::draw (dl, v.p, site, period);
    MOPPE_CHECK (!dl.empty ());
    for (const auto& a : dl.vertices ()) {
      MOPPE_CHECK (std::abs (a.px) + std::abs (a.py) + std::abs (a.pz) < 10.f);
      MOPPE_CHECK (std::isfinite (a.nx + a.ny + a.nz));
    }
    dl.clear ();
    sand::draw (dl, v.p, site, period);
    MOPPE_CHECK (dl.empty ());
  }
}
