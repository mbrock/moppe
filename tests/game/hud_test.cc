#include <moppe/game/hud.hh>
#include <moppe/game/range_obstacles.hh>
#include <moppe/game/scan.hh>
#include <moppe/game/target_range.hh>
#include <moppe/render/screen.hh>
#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <limits>
#include <vector>

using namespace moppe;

MOPPE_TEST (screen_rect_edges_and_slider_positions_are_in_display_points) {
  using u::pt;
  render::ScreenRect a { 10.f * pt, 14.f * pt, 64.f * pt, 28.f * pt };
  auto b = a;
  b.x += a.w;
  MOPPE_CHECK (a.contains (b.x, b.y));
  MOPPE_CHECK (!a.contains_half_open (b.x, b.y));
  MOPPE_CHECK (b.contains_half_open (b.x, b.y));
  MOPPE_CHECK (!a.overlaps (b) && a.overlaps (b, 1.f * pt));
  MOPPE_CHECK (a.horizontal_fraction (a.x - 1.f * pt) == proportion_t {});
  MOPPE_CHECK (a.horizontal_fraction (a.x + a.w / 2) == .5f * proportion[one]);
  MOPPE_CHECK (a.horizontal_fraction (b.x + 5.f * pt) == 1.f * proportion[one]);
  MOPPE_CHECK (render::ScreenRect {}.horizontal_fraction (a.x) ==
               proportion_t {});
}

namespace {
  template <typename A, typename B>
  concept addable = requires (A a, B b) { a + b; };
}

// Points on the screen, pixels in a raster, and metres in the world are
// three dimensions: none adds to another, and the host's pointer readings
// are the HUD's points.
static_assert (!addable<points_t, pixels_t>);
static_assert (!addable<points_t, meters_t>);
static_assert (!addable<pixels_t, meters_t>);
static_assert (addable<points_t, decltype (display_points (1.0f))>);

namespace {
  using Mark = game::HudState::Waymark;

  Mark at (std::uint64_t who, float x, float y, bool in_view = true) {
    Mark mark;
    mark.who = who;
    mark.x = x * u::pt;
    mark.y = y * u::pt;
    mark.in_view = in_view;
    mark.alpha = 1.0f * opacity[one];
    return mark;
  }

  // A marker stands over its members' middle, 40 points square alone
  // and 30 wider for each further member, as a group's block widens
  // with what it lists.
  std::vector<unsigned> grouped (const std::vector<Mark>& marks,
                                 std::vector<std::uint64_t> before = {}) {
    auto groups = game::group_waymarks (
      marks,
      [&] (unsigned group) {
        points_t x = 0.0f * u::pt, y = 0.0f * u::pt;
        int n = 0;
        for (unsigned i = 0; i < marks.size (); ++i)
          if (group & (1u << i)) {
            x += marks[i].x;
            y += marks[i].y;
            ++n;
          }
        x /= static_cast<float> (n);
        y /= static_cast<float> (n);
        const points_t half = (20.0f + 15.0f * (n - 1)) * u::pt;
        const points_t tall = 20.0f * u::pt;
        return game::HudBox { x - half, y - tall, x + half, y + tall };
      },
      before);
    std::ranges::sort (groups);
    return groups;
  }
}

MOPPE_TEST (only_one_vehicle_near_the_centre_gets_a_quiet_silhouette) {
  game::VehicleWaymarks focus;
  const auto select = [&] (std::span<Mark> marks) {
    return focus.select (marks, 800.0f * u::pt, 600.0f * u::pt, false);
  };
  std::array marks { at (Mark::of (game::Machine::jeep), 400, 300, false),
                     at (Mark::of (game::Machine::bike), 710, 300),
                     at (Mark::of (game::Machine::plane), 470, 300),
                     at (Mark::of (game::Machine::boat), 400, 300) };
  MOPPE_CHECK (select (std::span (marks).first (2)) == 0);
  MOPPE_CHECK (select (marks) == 1);
  MOPPE_CHECK (marks[0].who == Mark::of (game::Machine::boat));
  MOPPE_CHECK (marks[0].alpha < 0.8f * opacity[one]);
  MOPPE_CHECK (marks[0].alpha > marks[2].alpha);
  MOPPE_CHECK (marks[2].alpha > 0.0f * opacity[one]);
}

MOPPE_TEST (a_glance_between_parked_cars_keeps_the_same_silhouette) {
  game::VehicleWaymarks focus;
  const unsigned jeep = Mark::of (game::Machine::jeep);
  const unsigned caddy = Mark::of (game::Machine::caddy);
  const auto held = [&] (points_t pan) {
    std::array marks { at (jeep, 340, 300), at (caddy, 460, 300) };
    for (auto& mark : marks)
      mark.x -= pan;
    MOPPE_CHECK (focus.select (marks, 800.0f * u::pt, 600.0f * u::pt, false) ==
                 1);
    return marks[0].who;
  };
  MOPPE_CHECK (held (-12.0f * u::pt) == jeep);
  MOPPE_CHECK (held (3.0f * u::pt) == jeep);
  MOPPE_CHECK (held (35.0f * u::pt) == caddy);
}

MOPPE_TEST (a_scan_finds_only_the_nearest_few_rides_even_behind_the_player) {
  game::VehicleWaymarks focus;
  std::array marks { at (Mark::of (game::Machine::jeep), 400, 300),
                     at (Mark::of (game::Machine::bike), 710, 300, false),
                     at (Mark::of (game::Machine::plane), 470, 300),
                     at (Mark::of (game::Machine::boat), 400, 300) };
  marks[0].metres = 55.0f * u::m;
  marks[1].metres = 20.0f * u::m;
  marks[2].metres = 40.0f * u::m;
  marks[3].metres = 30.0f * u::m;
  MOPPE_CHECK (focus.select (marks, 800.0f * u::pt, 600.0f * u::pt, true) == 3);
  MOPPE_CHECK (marks[0].who == Mark::of (game::Machine::bike));
  MOPPE_CHECK (!marks[0].in_view);
  MOPPE_CHECK (marks[2].metres == 40.0f * u::m);
}

MOPPE_TEST (a_vehicle_lights_up_with_the_scan_ring_across_a_seam) {
  const plan_extent_t period = plan_extent (2000.0f * u::m, 2000.0f * u::m);
  game::Scan scan;
  scan.start (position (Vec3 (1990, 0, 0)), game::play_time (10), {});
  const position_t bike = position (Vec3 (38, 0, 0));
  const position_t car = position (Vec3 (51, 0, 0));
  const auto lit = [&] (game::play_time_t now) {
    return scan.shown_at (bike, period, now);
  };
  // 38 m past the seam is 48 m from the pulse, two seconds at 24 m/s.
  MOPPE_CHECK (lit (game::play_time (11.9)) == 0.0f * proportion[one]);
  MOPPE_CHECK (lit (game::play_time (12.5)) == 1.0f * proportion[one]);
  MOPPE_CHECK (scan.shown_at (car, period, game::play_time (14)) ==
               0.0f * proportion[one]);
  MOPPE_CHECK (lit (game::play_time (24.5)) < 1.0f * proportion[one]);
  MOPPE_CHECK (lit (game::play_time (24.5)) > 0.0f * proportion[one]);
  MOPPE_CHECK (lit (game::play_time (25.5)) == 0.0f * proportion[one]);
}

MOPPE_TEST (local_chart_pins_fade_out_instead_of_crowding_the_rim) {
  game::HudState::Chart::Pin pin;
  const points_t rim = 80.0f * u::pt;
  MOPPE_CHECK (pin.visibility (0.5f * rim, rim) == 1.0f * opacity[one]);
  MOPPE_CHECK (pin.visibility (0.9f * rim, rim) < 1.0f * opacity[one]);
  MOPPE_CHECK (pin.visibility (0.9f * rim, rim) > 0.0f * opacity[one]);
  MOPPE_CHECK (pin.visibility (rim, rim) == 0.0f * opacity[one]);
  pin.keep_bearing = true;
  MOPPE_CHECK (pin.visibility (10.0f * rim, rim) == 1.0f * opacity[one]);
}

MOPPE_TEST (waymarks_whose_markers_would_meet_share_one) {
  // Boxes 40 wide: centres 45 apart leave a 5-point gap, which joins;
  // 47 apart leave 7, which does not.
  MOPPE_CHECK (grouped ({ at (Mark::of (game::Machine::bike), 100, 100),
                          at (Mark::of (game::Machine::jeep), 145, 100) }) ==
               std::vector<unsigned> { 3 });
  MOPPE_CHECK (grouped ({ at (Mark::of (game::Machine::bike), 100, 100),
                          at (Mark::of (game::Machine::jeep), 147, 100) }) ==
               (std::vector<unsigned> { 1, 2 }));
  // The other player and a place join machines just as machines do.
  MOPPE_CHECK (grouped ({ at (Mark::Companion, 100, 100),
                          at (Mark::Place, 100, 120),
                          at (Mark::of (game::Machine::boat), 500, 100) }) ==
               (std::vector<unsigned> { 3, 4 }));
  // A mark in view and one pinned to the edge point different ways, and
  // a faded-out mark is not drawn at all.
  MOPPE_CHECK (
    grouped ({ at (Mark::of (game::Machine::bike), 100, 100),
               at (Mark::of (game::Machine::jeep), 100, 100, false) }) ==
    (std::vector<unsigned> { 1, 2 }));
  auto faded = at (Mark::of (game::Machine::jeep), 100, 100);
  faded.alpha = 0.0f * opacity[one];
  MOPPE_CHECK (grouped ({ at (Mark::of (game::Machine::bike), 100, 100),
                          faded }) == std::vector<unsigned> { 1 });
}

MOPPE_TEST (waymark_groups_grow_until_no_two_markers_meet) {
  // The third's marker keeps 20 points clear of either of the first
  // two's alone, but the wider marker of the pair they make reaches it.
  MOPPE_CHECK (grouped ({ at (Mark::of (game::Machine::bike), 0, 0),
                          at (Mark::of (game::Machine::jeep), 0, 30),
                          at (Mark::of (game::Machine::tractor), 60, 15),
                          at (Mark::of (game::Machine::caddy), 400, 0) }) ==
               (std::vector<unsigned> { 7, 8 }));
}

MOPPE_TEST (waymark_groups_part_only_past_a_wider_gap) {
  // 20 points apart: alone they stay apart, but a group they formed
  // last frame holds; at 31 it lets go.
  const std::vector<Mark> close { at (Mark::of (game::Machine::bike), 0, 0),
                                  at (Mark::of (game::Machine::jeep), 60, 0) };
  MOPPE_CHECK (grouped (close) == (std::vector<unsigned> { 1, 2 }));
  MOPPE_CHECK (
    grouped (close,
             { Mark::of (game::Machine::bike) | Mark::of (game::Machine::jeep) |
               Mark::of (game::Machine::boat) }) ==
    std::vector<unsigned> { 3 });
  MOPPE_CHECK (grouped ({ at (Mark::of (game::Machine::bike), 0, 0),
                          at (Mark::of (game::Machine::jeep), 71, 0) },
                        { Mark::of (game::Machine::bike) |
                          Mark::of (game::Machine::jeep) }) ==
               (std::vector<unsigned> { 1, 2 }));
  // Being together with someone else does not count.
  MOPPE_CHECK (grouped (close,
                        { Mark::of (game::Machine::bike) |
                          Mark::of (game::Machine::boat) }) ==
               (std::vector<unsigned> { 1, 2 }));
}

MOPPE_TEST (hud_guards_overlong_waymarks_and_unloaded_draw_paths) {
  // More than 32 marks must not shift past unsigned width.
  std::vector<Mark> many;
  many.reserve (36);
  for (int i = 0; i < 36; ++i)
    many.push_back (at (
      Mark::of (game::Machine::bike), static_cast<float> (i) * 100.0f, 0.0f));
  const auto groups = game::group_waymarks (
    many,
    [&] (unsigned group) {
      const unsigned idx = static_cast<unsigned> (std::countr_zero (group));
      const points_t x = many[idx].x;
      return game::HudBox {
        x - 10.0f * u::pt, -10.0f * u::pt, x + 10.0f * u::pt, 10.0f * u::pt
      };
    },
    {});
  MOPPE_CHECK (groups.size () == 32u);

  // Drawing before Hud::load() with out-of-range counts and non-finite dt
  // must stay safe and restore DrawList state.
  game::Hud hud;
  hud.set_diagnostics (true);
  game::HudState st;
  st.frame_time = std::numeric_limits<float>::quiet_NaN () * u::s;
  st.heading = -7.5f * moppe::heading[si::radian];
  st.waymark_count = 99;
  st.waymarks[0] = at (Mark::Place, 100.0f, 100.0f);
  st.waymarks[0].name = nullptr;
  st.button_offer_count = 99;
  st.prompt_keyed = "Act";
  st.prompt_unkeyed = nullptr;
  st.chart.pin_count = 999;

  render::DrawList dl;
  render::TextList text;
  hud.draw (dl, text, st, 1280.0f * u::pt, 720.0f * u::pt);
  game::ActionWheel wheel;
  wheel.vehicles (game::Machine::bike, {});
  hud.draw_action_wheel (dl, text, 1280.0f * u::pt, 720.0f * u::pt, wheel);
  game::Hud::MultiplayerView mp;
  hud.draw_multiplayer_menu (dl, text, 1280.0f * u::pt, 720.0f * u::pt, mp);
  MOPPE_CHECK (text.empty ());
}

MOPPE_TEST (multiplayer_rows_fit_and_pick_the_player_on_screen) {
  game::Hud::MultiplayerView view;
  for (int count = 0; count <= int (game::max_companions); ++count) {
    view.peers.resize (count);
    for (auto extent : { std::pair { 1280, 720 },
                         std::pair { 640, 360 },
                         std::pair { 375, 812 } }) {
      const auto width = float (extent.first) * u::pt;
      const auto height = float (extent.second) * u::pt;
      const auto panel = view.layout (width, height);
      for (int row = 0; row < count + view.connections; ++row) {
        const auto y = panel.row (row);
        MOPPE_CHECK (y > points_t {} && y < height);
        MOPPE_CHECK (panel.hit (panel.x, y) == row);
        MOPPE_CHECK (panel.hit (panel.x + 168.f * panel.unit, y) == row);
        MOPPE_CHECK (panel.hit (points_t {}, y) == -1);
      }
    }
  }
}

MOPPE_TEST (scan_titles_change_sides_before_touching_nearer_names) {
  constexpr auto pt = 1.f * u::pt;
  game::ScanTag caddy { { 232 * pt,
                          27 * pt,
                          13 * pt,
                          59 * pt,
                          { 245 * pt, 43 * pt, 294 * pt, 75 * pt },
                          false },
                        {},
                        game::Machine::caddy,
                        true };
  game::ScanTag jeep { { 192 * pt,
                         27 * pt,
                         13 * pt,
                         59 * pt,
                         { 205 * pt, 43 * pt, 241 * pt, 75 * pt },
                         false },
                       {},
                       game::Machine::jeep,
                       true };
  const auto w = 480 * pt, h = 270 * pt;
  const std::array near { caddy };
  MOPPE_CHECK (game::place_scan_tag (jeep, w, h, near, {}));
  const auto& b = jeep.bounds;
  MOPPE_CHECK (jeep.named && b.left && b.x == 192 * pt);
  MOPPE_CHECK (b.label.right == 179 * pt);
  MOPPE_CHECK (b.contains (160 * pt, 61 * pt, true));
  MOPPE_CHECK (!b.contains (222 * pt, 61 * pt, true));
  MOPPE_CHECK (!game::place_scan_tag (caddy, w, h, near, {}));
}

MOPPE_TEST (scanner_protects_the_chart_and_pressable_prompts) {
  constexpr auto pt = 1.f * u::pt;
  const auto w = 480 * pt, h = 270 * pt;
  const game::Hud hud;
  const auto chart = hud.chart_bounds (w, h);
  MOPPE_CHECK (chart.left >= points_t {} && chart.top > 80 * pt);
  MOPPE_CHECK (chart.right < 150 * pt && chart.bottom < h);
  const std::array outside {
    chart, game::HudBox { 154 * pt, 195 * pt, 365 * pt, 263 * pt }
  };
  game::ScanTag cap { { 168 * pt,
                        180 * pt,
                        13 * pt,
                        165 * pt,
                        { 90 * pt, 149 * pt, 155 * pt, 181 * pt },
                        true },
                      {},
                      game::Specimen {},
                      true };
  MOPPE_CHECK (game::place_scan_tag (cap, w, h, {}, outside));
  MOPPE_CHECK (cap.named && !cap.bounds.left);
  const auto inside = cap;
  const std::array block {
    chart, game::HudBox { 180 * pt, 120 * pt, 336 * pt, 264 * pt }
  };
  MOPPE_CHECK (game::place_scan_tag (cap, w, h, {}, block));
  MOPPE_CHECK (!cap.named && cap.bounds.contains (168 * pt, 180 * pt, false));
  cap = inside;
  cap.bounds.y = 215 * pt;
  MOPPE_CHECK (!game::place_scan_tag (cap, w, h, {}, outside));
}

MOPPE_TEST (the_stop_label_clears_a_letter_without_moving_the_stop) {
  const game::Hud hud;
  for (auto h : { 180.f * u::pt, 540.f * u::pt, 1080.f * u::pt }) {
    const auto w = h * 1.77f;
    const auto margin = h * .18f;
    const auto y = .1f * h;
    const auto x = .5f * w;
    const auto note =
      hud.callout (x, y, w, h, "Kärrbacken", "Bus", false, margin);
    MOPPE_CHECK (note.x == x && note.y == y);
    MOPPE_CHECK (note.label.top >= margin - .001f * u::pt);
    MOPPE_CHECK (note.label.bottom < h);
    MOPPE_CHECK (note.contains (x, y, true));
    const auto plain = hud.callout (x, y, w, h, "Kärrbacken", "Bus", false);
    MOPPE_CHECK (note.line_y >= plain.line_y);
  }
}

MOPPE_TEST (only_the_visible_corner_chart_intercepts_a_walk_or_ride) {
  game::MapViewTransform view;
  view.screen_cx = 90.f * u::pt;
  view.screen_cy = 360.f * u::pt;
  view.span_x = 500.f * u::m;
  view.scale = .24f * u::pt / u::m;
  MOPPE_CHECK (view.within_chart (90.f * u::pt, 360.f * u::pt));
  MOPPE_CHECK (view.within_chart (90.f * u::pt, 419.f * u::pt));
  MOPPE_CHECK (!view.within_chart (90.f * u::pt, 421.f * u::pt));
  MOPPE_CHECK (!view.within_chart (140.f * u::pt, 410.f * u::pt));
  view.alpha = .05f * opacity[one];
  MOPPE_CHECK (!view.within_chart (90.f * u::pt, 360.f * u::pt));
}

MOPPE_TEST (range_sight_stops_at_the_target_face_and_respects_cover) {
  game::TargetRange range;
  mov::TrunkField field;
  field.set_trunks ({}, plan_extent (320.f * u::m, 320.f * u::m));
  const auto eye = position ({ 20, 2, 20 });
  range.props[0] = position ({ 20, 2, 34 });
  range.props[6] = position ({ 20, 2, 27 });
  game::range_obstacles (field, 1, range);
  field.focus (eye);
  MOPPE_CHECK (game::range_visible (field, eye, range.props[6], true));
  MOPPE_CHECK (!game::range_visible (field, eye, range.props[0], false));
  range.down[6] = true;
  game::range_obstacles (field, 1, range);
  MOPPE_CHECK (game::range_visible (field, eye, range.props[0], false));
  MOPPE_CHECK (
    field.cast_mover (eye, {}, {}, .1f * u::m, range.props[0] - eye) <
    1.f * proportion[one]);
}

MOPPE_TEST (range_requires_equipment_and_protects_animals_from_both_weapons) {
  game::TargetRange range;
  range.width = 800.f * u::pt;
  range.height = 500.f * u::pt;
  range.near = true;
  range.focal = 400.f * u::pt;
  range.ahead = unit_direction (Vec3 (0, 0, 1));
  range.right = unit_direction (Vec3 (1, 0, 0));
  range.up = unit_direction (Vec3 (0, 1, 0));
  range.principal = { 400.f * u::pt, 250.f * u::pt };
  range.aim = range.principal;
  range.visible[0] = range.props[0] = position (Vec3 (0, 0, 14));
  range.clear[0] = true;
  MOPPE_CHECK (!range.fire ());
  range.equip ();
  range.shields.push_back ({ range.aim, 20.f * u::pt });
  MOPPE_CHECK (!range.fire () && range.shots == 0);
  range.shields.clear ();
  MOPPE_CHECK (range.fire () && range.down[0] && range.score == 25);
  MOPPE_CHECK (!range.fire ());
  range.tick (1.f * u::s);
  for (int i = 5; i < 8; ++i) {
    range.visible[i] = range.props[i] = position (Vec3 ((i - 6) * 1.55f, 0, 9));
    range.clear[i] = true;
  }
  MOPPE_CHECK (range.fire () && !range.down[6]);
  range.tick (1.f * u::s);
  range.equip ();
  range.shields.push_back ({ range.aim, 20.f * u::pt });
  range.reset ();
  MOPPE_CHECK (range.rocket && !range.fire ());
  range.shields.clear ();
  MOPPE_CHECK (range.fire () && range.flying && !range.down[6]);
  range.tick (range.flight);
  MOPPE_CHECK (range.down[5] && range.down[6] && range.down[7]);
  MOPPE_CHECK (range.score == 15 && !range.flying);
  MOPPE_CHECK (range.bells.count == 0);
}

MOPPE_TEST (range_plays_the_five_hits_once_and_harmonises_an_echo) {
  game::TargetRange g;
  g.equip ();
  g.width = 800.f * u::pt;
  g.height = 500.f * u::pt;
  g.near = true;
  g.focal = 400.f * u::pt;
  g.ahead = unit_direction (Vec3 (0, 0, 1));
  g.right = unit_direction (Vec3 (1, 0, 0));
  g.up = unit_direction (Vec3 (0, 1, 0));
  g.principal = { 400.f * u::pt, 250.f * u::pt };
  for (int i = 0; i < 5; ++i) {
    g.visible[i] = g.props[i] = position (Vec3 ((i - 2) * 2, 0, 10));
    g.clear[i] = true;
  }
  for (bool echo : { true, false }) {
    g.reset ();
    const auto& song = g.bells;
    if (echo) {
      g.bells.waiting = true;
      g.tick (5.f * u::s);
      MOPPE_CHECK (!g.fire () && !song.cursor);
      g.bells.waiting = false;
      g.bells.friend_call = { 5, 1, 4 };
    }
    std::vector<int> order;
    for (int i = 0; i < 3; ++i) {
      g.tick (song.beat);
      order.push_back (
        int (std::ranges::min_element (song.since) - song.since.begin ()));
    }
    if (echo)
      MOPPE_CHECK (order == std::vector<int> ({ 4, 0, 3 }));
    for (int i = 4; i >= 0; --i)
      if (std::ranges::find (order, i) == order.end ())
        order.push_back (i);
    if (!echo)
      std::swap (order[0], order[1]);
    for (int lane : order) {
      g.tick (song.beat);
      g.aim = { (240.f + lane * 80.f) * u::pt, g.principal.y };
      MOPPE_CHECK (g.fire () && g.down[lane]);
    }
    MOPPE_CHECK (g.score == 125 && song.echo () == echo);
    g.tick (song.beat);
    for (int lane : order) {
      g.tick (song.beat);
      MOPPE_CHECK (song.since[lane] == seconds_t {} && !song.finished ());
    }
    g.tick (song.beat * 1.6f);
    MOPPE_CHECK (song.finished () && (song.since[2] == seconds_t {}) == echo);
    g.tick (10.f * u::s);
    MOPPE_CHECK (std::ranges::min (song.since) >= 10.f * u::s);
  }
}

MOPPE_TEST (range_aim_tracks_the_world_after_walking_sideways) {
  game::TargetRange range;
  range.equip ();
  range.width = 800.f * u::pt;
  range.height = 500.f * u::pt;
  range.near = true;
  range.focal = 400.f * u::pt;
  range.ahead = unit_direction (Vec3 (0, 0, 1));
  range.right = unit_direction (Vec3 (1, 0, 0));
  range.up = unit_direction (Vec3 (0, 1, 0));
  range.principal = { 400.f * u::pt, 250.f * u::pt };
  range.aim = range.principal;
  range.visible[2] = range.props[2] = position (Vec3 (0, 1, 10));
  range.clear[2] = true;
  range.eye = position (Vec3 (2, 1, 0));
  MOPPE_CHECK (range.fire () && range.score == 0);
  range.tick (1.f * u::s);
  range.keys.left = true;
  range.tick (.32f * u::s);
  range.keys.left = false;
  MOPPE_CHECK (range.fire () && range.score == 25);
  range.reset ();
  range.near = false;
  MOPPE_CHECK (range.fire () && range.score == 0);
}

MOPPE_TEST (range_keyboard_aim_stops_at_edges_and_resets_on_equip) {
  game::TargetRange range;
  range.equip ();
  range.width = 800.f * u::pt;
  range.height = 500.f * u::pt;
  range.aim = { 400.f * u::pt, 250.f * u::pt };
  range.keys.right = range.keys.up = true;
  range.tick (.2f * u::s);
  MOPPE_CHECK (range.keyboard_aim);
  MOPPE_CHECK (range.aim.x > 435.f * u::pt && range.aim.x < 436.f * u::pt);
  MOPPE_CHECK (range.aim.y > 214.f * u::pt && range.aim.y < 215.f * u::pt);
  range.keys = {};
  const auto stopped = range.aim;
  range.tick (1.f * u::s);
  MOPPE_CHECK (range.aim.x == stopped.x && range.aim.y == stopped.y);
  range.equip ();
  range.keys.down = range.keys.left = true;
  range.tick (5.f * u::s);
  MOPPE_CHECK (range.rocket && range.aim.x == points_t {} &&
               range.aim.y == range.height);
  range.active = false;
  range.equip ();
  MOPPE_CHECK (!range.keys.left && !range.keys.down && !range.keyboard_aim);
}
