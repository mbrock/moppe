#include <moppe/game/action_wheel.hh>
#include <moppe/platform/input.hh>
#include <moppe/platform/sdl/cursor.hh>
#include <moppe/shared/cursor.hh>

#include <tests/test.hh>

#include <filesystem>
#include <fstream>
#include <limits>

namespace moppe::game {
  MOPPE_TEST (a_wheel_cursor_previews_the_same_wedge_without_choosing_it) {
    using Hit = ActionWheel::Hit;
    ActionWheel wheel;
    wheel.main_menu (true);
    for (auto dt : { 0.f, .16f, .4f }) {
      wheel.tick (dt * u::s);
      const auto l = wheel.layout (800.f * u::pt, 450.f * u::pt);
      MOPPE_CHECK (wheel.hit (l, l.x, l.y).kind == Hit::none);
      const auto outside = wheel.hit (l, l.x + 1.1f * l.radius, l.y);
      MOPPE_CHECK (!outside && outside.kind == Hit::outside);
      for (int i = 0; i < wheel.count (); ++i) {
        const auto [x, y] = l.project (wheel.angle (i), .7f * l.radius);
        const auto hit = wheel.hit (l, x, y);
        MOPPE_CHECK (hit.kind == Hit::option && hit.index == i);
        MOPPE_CHECK (wheel.index () == 0 && wheel.controller ());
      }
    }
    MOPPE_CHECK (wheel.navigate (WheelAction::new_world));
    const auto l = wheel.layout (800.f * u::pt, 450.f * u::pt);
    // Neither side owns the seam of a destructive confirmation.
    MOPPE_CHECK (!wheel.hit (l, l.x, l.y - .7f * l.radius));
    MOPPE_CHECK (wheel.selected ().kind == WheelAction::back);
    wheel.vehicles (Machine::bike, {});
    const auto fleet = wheel.layout (800.f * u::pt, 450.f * u::pt);
    const auto y = fleet.tab_y ();
    const auto work = wheel.hit (fleet, fleet.tab_x (1), y);
    MOPPE_CHECK (work.kind == Hit::fleet_tab && work.index == 1);
    MOPPE_CHECK (
      !wheel.hit (fleet, .5f * (fleet.tab_x (1) + fleet.tab_x (2)), y));
    MOPPE_CHECK (!wheel.point (work, false) && wheel.page () == wheel.road);
    MOPPE_CHECK (!wheel.point (work, true) && wheel.page () == wheel.work);
  }

  MOPPE_TEST (the_controls_cursor_skips_the_gaps_and_body_copy) {
    using Hit = ActionWheel::Hit;
    for (bool tall : { false, true }) {
      ActionWheel wheel;
      wheel.main_menu (false);
      MOPPE_CHECK (wheel.navigate (WheelAction::controls));
      const auto l = wheel.guide_layout ((tall ? 390.f : 800.f) * u::pt,
                                         (tall ? 844.f : 450.f) * u::pt);
      MOPPE_CHECK (!wheel.hit (l, l.x, l.y));
      MOPPE_CHECK (!wheel.hit (l, l.x, l.tab_y ()));
      const auto tab = wheel.hit (l, l.tab_x (2), l.tab_y ());
      MOPPE_CHECK (tab.kind == Hit::chapter && tab.index == 2);
      MOPPE_CHECK (!wheel.point (tab, false) && wheel.index () == 0);
      MOPPE_CHECK (!wheel.point (tab, true) && wheel.index () == 2);
      const auto back = wheel.hit (l, l.back_x (), l.footer_y ());
      MOPPE_CHECK (back.kind == Hit::back && wheel.point (back, true));
      wheel.close ();
      MOPPE_CHECK (!wheel.hit (l, l.back_x (), l.footer_y ()));
    }
  }

  MOPPE_TEST (compass_cursor_keeps_a_subpixel_hotspot_in_every_cue) {
    for (auto cue : { CursorCue::point,
                      CursorCue::choose,
                      CursorCue::drag,
                      CursorCue::menu,
                      CursorCue::blocked }) {
      render::CurveList origin, moved;
      append_cursor (origin, {}, {}, cue);
      append_cursor (moved, 109.375f * u::pt, 73.875f * u::pt, cue);
      MOPPE_CHECK (!origin.empty () && moved.size () == origin.size ());
      bool touches_tip = false, dark = false, light = false, glow = false;
      for (std::size_t i = 0; i < origin.size (); ++i) {
        const auto& a = origin.curves ()[i];
        const auto& b = moved.curves ()[i];
        for (int j = 0; j < 3; ++j) {
          const auto* p = j == 2 ? a.p2w : a.p01 + 2 * j;
          const auto* q = j == 2 ? b.p2w : b.p01 + 2 * j;
          MOPPE_CHECK (p[0] >= 0.f && p[0] <= 24.f);
          MOPPE_CHECK (p[1] >= 0.f && p[1] <= 24.f);
          touches_tip |= p[0] == 0.f && p[1] == 0.f;
          MOPPE_CHECK_NEAR (q[0] - p[0], 109.375f, .00002f);
          MOPPE_CHECK_NEAR (q[1] - p[1], 73.875f, .00002f);
        }
        dark |= a.fill[1] < .2f && a.fill[3] > .9f;
        light |= a.fill[1] > .9f && a.fill[3] > .9f;
        glow |= a.style[1] < 0.f && a.style[0] > 1.f && a.casing[3] > 0.f;
      }
      MOPPE_CHECK (touches_tip && dark && light && glow);
    }
  }

  MOPPE_TEST (tap_stays_at_the_press_and_fades_away) {
    render::CurveList first, late, gone;
    append_tap (first, 6.25f * u::pt, 17.f * u::pt, {});
    append_tap (late, 6.25f * u::pt, 17.f * u::pt, .16f * u::s);
    append_tap (gone, 6.25f * u::pt, 17.f * u::pt, .25f * u::s);
    MOPPE_CHECK (first.size () == 1 && late.size () == 1 && gone.empty ());
    const auto& a = first.curves ()[0];
    const auto& b = late.curves ()[0];
    MOPPE_CHECK (a.p01[0] == 6.25f && a.p01[1] == 17.f);
    MOPPE_CHECK (a.p01[0] == b.p01[0] && a.p01[1] == b.p01[1]);
    MOPPE_CHECK (a.fill[3] > b.fill[3] && a.p2w[2] < b.p2w[2]);
  }

  MOPPE_TEST (cursor_cannot_poison_other_hud_strokes_with_invalid_input) {
    render::CurveList hud;
    hud.add_line (10, 20, 15, 25, 1, {}, 1);
    append_cursor (hud, std::numeric_limits<float>::quiet_NaN () * u::pt, {});
    append_cursor (hud, {}, std::numeric_limits<float>::infinity () * u::pt);
    MOPPE_CHECK (hud.size () == 1);
    append_cursor (hud, 1.f * u::pt, 2.f * u::pt);
    MOPPE_CHECK (hud.size () > 1 && hud.curves ().front ().p01[0] == 10);
  }

  MOPPE_TEST (only_the_focused_free_viewport_owns_the_pointer) {
    platform::sdl::CursorView view { .width = 480.f * u::pt,
                                     .height = 270.f * u::pt,
                                     .draws = true,
                                     .focused = true,
                                     .using_mouse = true };
    const platform::CursorPosition mouse { 479.75f * u::pt, {} };
    const auto release = [&] (platform::CursorPosition p) {
      const auto actual = view.choose (p);
      MOPPE_CHECK (!actual.hide_system && !actual.tip);
    };
    const auto free = view.choose (mouse);
    MOPPE_CHECK (free.hide_system && free.tip && free.tip->x == mouse.x);
    release ({ -.25f * u::pt, {} });
    release ({ view.width, {} });
    release ({ {}, view.height });
    view.using_mouse = false;
    const auto pad = view.choose (mouse);
    MOPPE_CHECK (pad.hide_system && !pad.tip);
    view.using_mouse = true;
    view.focused = false;
    release (mouse);
    view.focused = true;
    view.relative = true;
    release (mouse);
    view.relative = false;
    view.draws = false;
    release (mouse);
  }

  MOPPE_TEST (the_idle_riding_pointer_fades_without_moving_its_tip) {
    render::CurveList normal, dim, gone;
    const auto draw = [] (auto& ink, seconds_t parked) {
      append_cursor (
        ink, 320.5f * u::pt, 134.f * u::pt, CursorCue::choose, parked);
    };
    draw (normal, {});
    draw (dim, 2.075f * u::s);
    draw (gone, 3.f * u::s);
    MOPPE_CHECK (!normal.empty () && dim.size () == normal.size ());
    MOPPE_CHECK (gone.empty ());
    for (std::size_t i = 0; i < dim.size (); ++i) {
      const auto& a = normal.curves ()[i];
      const auto& b = dim.curves ()[i];
      MOPPE_CHECK_NEAR (b.fill[3], .5f * a.fill[3], .001f);
      MOPPE_CHECK_NEAR (b.casing[3], .5f * a.casing[3], .001f);
      MOPPE_CHECK (a.p01[0] == b.p01[0] && a.p01[1] == b.p01[1]);
    }
  }

  MOPPE_TEST (a_scripted_cursor_needs_no_window_and_never_takes_the_mouse) {
    platform::sdl::CursorView view { .width = 800.f * u::pt,
                                     .height = 450.f * u::pt,
                                     .draws = true,
                                     .automated = true,
                                     .using_mouse = true };
    const platform::CursorPosition mouse { 20.f * u::pt, 10.f * u::pt };
    const platform::CursorPosition point { 286.5f * u::pt, 201.f * u::pt };
    const auto filmed = view.choose (mouse, point);
    MOPPE_CHECK (!filmed.hide_system && filmed.tip);
    MOPPE_CHECK (filmed.tip->x == point.x && filmed.tip->y == point.y);
    MOPPE_CHECK (!view.choose (mouse).tip);
    view.focused = true;
    MOPPE_CHECK (!view.choose (mouse).tip);
    view.relative = true;
    MOPPE_CHECK (!view.choose (mouse, point).tip);
  }

  MOPPE_TEST (remote_stages_only_absolute_cursor_commands_when_due) {
    struct Receiver : platform::Game {
      void setup (render::Renderer&, int, int) override {}
      void tick (seconds_t) override {}
      void render (render::Renderer&) override {}
    } game;
    const auto file =
      std::filesystem::temp_directory_path () / "moppe-cursor-test.txt";
    std::ofstream (file) << "seq 1\nlook 35 4\nwait .5\npoint 81.5 9.75\n"
                            "wait .5\npress 10 5\nrelease 11 7\n"
                            "wait .5\nscroll 21 22 -2\n";
    platform::RemoteControl remote (game, file.string ());
    remote.poll (platform::host_time (0));
    std::filesystem::remove (file);
    MOPPE_CHECK (!remote.take_cursor ());
    const auto check = [&] (double time, points_t x, points_t y) {
      remote.poll (platform::host_time (time));
      const auto cursor = remote.take_cursor ();
      MOPPE_CHECK (cursor && cursor->x == x && cursor->y == y);
      MOPPE_CHECK (!remote.take_cursor ());
    };
    check (.5, 81.5f * u::pt, 9.75f * u::pt);
    check (1., 11.f * u::pt, 7.f * u::pt);
    check (1.5, 21.f * u::pt, 22.f * u::pt);
  }
}
