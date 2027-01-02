#include <moppe/game/game.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/sand_controls.hh>
#include <moppe/game/yard_view.hh>
#include <moppe/shared/sand_play.hh>
#include <moppe/shared/wheel_face.hh>

#include <algorithm>
#include <string>
#include <utility>

namespace moppe::game {
  namespace {
    // Keep the controls legible before a reader knows the key names.
    // The scoop icon inverts into a pouring bucket once the teeth fill.
    void lever_icon (render::CurveList& curves,
                     SandLever lever,
                     points_t x,
                     points_t y,
                     bool loaded) {
      constexpr DisplayColor cream (.98f, .941f, .793f);
      constexpr DisplayColor mint (.495f, .97f, .752f);
      constexpr DisplayColor gold (1.f, .741f, .279f);
      const auto line = [&] (int ax,
                             int ay,
                             int bx,
                             int by,
                             DisplayColor c,
                             points_t r = 1.65f * u::pt) {
        curves.add_line (points_value (x + ax * u::pt),
                         points_value (y + ay * u::pt),
                         points_value (x + bx * u::pt),
                         points_value (y + by * u::pt),
                         points_value (r),
                         c,
                         1.f);
      };
      using enum SandLever;
      if (lever == scoop || lever == dump) {
        const auto tip = lever == dump || loaded;
        const auto sign = tip ? -1 : 1;
        line (-10, -1 * sign, -7, 7 * sign, mint);
        line (-7, 7 * sign, 7, 7 * sign, mint);
        line (7, 7 * sign, 10, -1 * sign, mint);
        for (auto [dx, dy] : { std::pair { -4, -4 }, { 1, -8 }, { 4, -2 } })
          line (dx, sign * dy, dx, sign * dy, gold, 2.3f * u::pt);
        return;
      }
      const int dx = (lever == right) - (lever == left);
      const int dy = (lever == lower) - (lever == raise);
      line (-9 * dx, -9 * dy, 9 * dx, 9 * dy, cream);
      for (int s : { -7, 7 })
        line (9 * dx, 9 * dy, dx - s * dy, dy + s * dx, cream);
    }
  }

  sand::Controls::Controls (const render::Renderer* renderer) {
    const auto safe = platform::safe_insets ();
    const auto right =
      display_points (renderer ? renderer->width_pts () : 0) - safe.right;
    width = right - safe.left;
    middle = safe.left + width / 2;
    top = safe.top + 31.f * u::pt;
    bottom = display_points (renderer ? renderer->height_pts () : 0) -
             safe.bottom - 34.f * u::pt;
    change_at = safe.left + 82.f * u::pt;
    exit_at = right - 67.f * u::pt;
    pitch = std::min (117.f * u::pt, (width - 16.f * u::pt) / 6);
  }

  points_t sand::Controls::centre (SandLever lever) const {
    return middle + pitch * (static_cast<int> (lever) - 2.5f);
  }

  namespace {
    // Leave the outing button in the safe upper left. Wrap the seven
    // utilities as a group rather than shrinking thumb targets.
    constexpr auto outing_space = 144.f * u::pt;
    constexpr auto wrap_width = outing_space + 7 * 48.f * u::pt;
    constexpr auto next_row = 57.f * u::pt;

    void country_badge (render::CurveList& curves,
                        render::TextList& text,
                        const render::Font& font,
                        sand::Controls::Button badge,
                        const country::Play& p) {
      const auto [x, y, slot] = badge;
      const auto side = slot / 2 - 27.f * u::pt;
      constexpr DisplayColor ink (.032f, .085f, .088f);
      static constexpr DisplayColor gold (1.f, .79f, .32f);
      constexpr DisplayColor mint (.49f, .97f, .75f);
      constexpr DisplayColor cream (1.f, .97f, .87f);
      curves.add_line (points_value (x - side),
                       points_value (y),
                       points_value (x + side),
                       points_value (y),
                       24.f,
                       ink,
                       .92f);
      const auto stroke = [&] (points_t centre,
                               int a,
                               int b,
                               int d,
                               int e,
                               DisplayColor colour,
                               points_t r = 1.6f * u::pt) {
        curves.add_line (points_value (centre + a * u::pt),
                         points_value (y + b * u::pt),
                         points_value (centre + d * u::pt),
                         points_value (y + e * u::pt),
                         points_value (r),
                         colour,
                         1.f);
      };
      // In shared-keyboard play both sets of controls are live.
      const bool both = !p.driving && !p.visitor;
      if (!p.driving) {
        const int h = both ? -9 : 0;
        for (int wheel : { -9, 9 }) {
          stroke (x - side, wheel, h + 4, wheel, h + 4, cream, 5.f * u::pt);
          stroke (x - side, wheel, h + 4, wheel, h + 4, ink, 2.5f * u::pt);
        }
        stroke (x - side, -9, h + 4, 4, h - 3, mint);
        stroke (x - side, -6, h - 2, 4, h - 2, mint);
        stroke (x - side, 9, h + 4, 3, h - 7, mint);
      }
      if (!p.visitor)
        lever_icon (curves,
                    SandLever::scoop,
                    x - side,
                    both ? y + 10.f * u::pt : y,
                    false);

      const auto line = [&] (int a,
                             int b,
                             int d,
                             int e,
                             DisplayColor colour = { 1.f, .79f, .32f }) {
        stroke (x + side, a, b, d, e, colour);
      };
      const auto& c = p.course;
      const bool home = c.crossing == country::garden;
      const bool arrived =
        c.celebration > seconds_t {} || (!p.driving && p.bike.done);
      std::string goal;
      if (home || arrived) {
        line (-11, 0, -4, 8, mint);
        line (-4, 8, 11, -9, mint);
        goal = home                           ? "All across!"
               : c.celebration > seconds_t {} ? "Across!"
                                              : "At the flag";
      } else if (p.driving && !p.count) {
        line (-11, 0, 11, 0, mint);
        line (4, -7, 11, 0, mint);
        line (4, 7, 11, 0, mint);
        goal = "Swap to ride";
      } else if (c.crossing == country::gorge) {
        line (-13, 0, -7, 9);
        line (-7, 9, 7, 9);
        line (7, 9, 13, 0);
        line (-7, 0, 7, 0, mint);
        line (0, -10, 0, -5, mint);
        goal = p.visitor ? "Cross the gaps" : "Fill the gaps";
      } else if (c.crossing == country::mountain) {
        line (-13, 8, -3, -10);
        line (-3, -10, 13, 8);
        line (-10, -1, 10, -1, mint);
        goal = p.visitor ? "Climb the hill" : "Shape the slope";
      } else if (c.crossing == country::keep) {
        for (int s : { -1, 1 }) {
          line (10 * s, 9, 10 * s, -10);
          line (10 * s, -4, 0, -4);
          line (5 * s, 9, 5 * s, 4, mint);
          line (5 * s, 4, 0, 1, mint);
        }
        goal = p.visitor ? "Through the arch" : "Clear the arch";
      } else if (c.crossing == country::bridge) {
        for (int i : { -9, -3, 3, 9 })
          line (i, -6, i, 2);
        line (-13, 6, 13, 6, mint);
        constexpr int span = country::bank - country::dock - 1;
        if (country::springboard (c))
          goal = p.visitor ? "Jump the gap" : "Jump or lay one";
        else if (c.planks == span)
          goal = "Ride across";
        else
          goal = "Bridge  " + std::to_string (c.planks) + "/" +
                 std::to_string (span);
      } else {
        line (-10, 10, -10, -10);
        line (-10, -10, 6, -5);
        line (6, -5, -10, 0);
        line (-5, 9, 12, 9, mint);
        if (c.lifting)
          goal = "Far bank";
        else if (p.driving)
          goal = "Lift a rider";
        else if (p.bike.x >= country::bank * country::pitch)
          goal = "Ride to the flag";
        else if (p.bike.waiting)
          goal = p.visitor ? "Lift requested" : "Lift the bike";
        else
          goal = "Flag a lift";
      }
      const auto limit = 2 * side - 32.f * u::pt;
      shared::menu_label (font,
                          text,
                          x,
                          y - 10.f * u::pt,
                          both        ? "Rider + Digger"
                          : p.driving ? "Digger"
                                      : "Rider",
                          14.f * u::pt,
                          limit,
                          gold);
      shared::menu_label (font,
                          text,
                          x,
                          y + 9.f * u::pt,
                          goal,
                          17.f * u::pt,
                          limit,
                          home ? mint : cream);
    }
  }

  sand::Controls::Button sand::Controls::country_pad (int i) const {
    if (i < country::signal)
      return { middle + pitch * (i - 2.5f), bottom, pitch };
    const bool wrap = width < wrap_width;
    const auto space = wrap ? width : width - outing_space;
    const auto slot = std::min (90.f * u::pt, space / 7);
    return { middle + width / 2 - slot * (country::leave - i + .5f),
             wrap ? top + next_row : top,
             slot };
  }

  sand::Controls::Button sand::Controls::country_goal () const {
    const auto first = country_pad (country::signal);
    const auto left = middle - width / 2 + outing_space;
    const auto space = first.x - first.slot / 2 - left;
    constexpr auto size = 260.f * u::pt;
    if (width < wrap_width)
      return { middle + outing_space / 2,
               top,
               std::min (size, width - outing_space) };
    if (space >= size)
      return { left + space / 2, top, size };
    return { middle, top + next_row, size };
  }

  int sand::Controls::country_button (points_t x, points_t y) const {
    for (int i = 0; i <= country::leave; ++i) {
      const auto pad = country_pad (i);
      if (abs (y - pad.y) < 27.f * u::pt && abs (x - pad.x) < pad.slot / 2)
        return i;
    }
    return -1;
  }

  bool sand::Controls::change (points_t x, points_t y) const {
    return abs (x - change_at) < 70.f * u::pt && abs (y - top) < 22.f * u::pt;
  }

  bool sand::Controls::exit (points_t x, points_t y) const {
    return abs (x - exit_at) < 56.f * u::pt && abs (y - top) < 22.f * u::pt;
  }

  std::optional<SandLever> sand::Controls::lever (points_t x,
                                                  points_t y) const {
    if (abs (y - bottom) < 29.f * u::pt)
      for (int i = 0; i < 6; ++i) {
        const auto key = static_cast<SandLever> (i);
        if (abs (x - centre (key)) < pitch / 2)
          return key;
      }
    return {};
  }

  std::optional<SandLever> sand::lever_key (platform::Key key) {
    using enum platform::Key;
    switch (key) {
    case Left:
    case A:
      return SandLever::left;
    case Right:
    case D:
      return SandLever::right;
    case Up:
    case W:
      return SandLever::raise;
    case Down:
    case S:
      return SandLever::lower;
    case Space:
    case Enter:
      return SandLever::scoop;
    case R:
      return SandLever::dump;
    default:
      return {};
    }
  }

  void sand::change_tool (SandPlay& p) {
    if (p.crew.paired) {
      if (p.crew.catching)
        build_tower (p);
      else if (p.digger.stroke == DigStroke::idle && p.falling.empty () &&
               p.castle.trip == seconds_t {}) {
        p.crew.passing = true;
        p.digger.levers = {};
      }
      return;
    }
    const bool mounted = p.digger.riding;
    end (p);
    if (mounted)
      begin (p);
    else
      mount (p);
  }

  void MoppeGame::sand_pointer (points_t x, points_t y) {
    if (!m_renderer || logic ().m_sand.country.active)
      return;
    const sand::Controls controls (m_renderer);
    if (controls.change (x, y) || controls.exit (x, y) ||
        (logic ().m_sand.digger.riding &&
         (controls.lever (m_point.tap_x, m_point.tap_y) ||
          controls.lever (x, y))))
      return;
    sand::pointer (logic ().m_sand,
                   x,
                   y,
                   display_points (m_renderer->width_pts ()),
                   display_points (m_renderer->height_pts ()));
  }

  void MoppeGame::focus_sand (bool enter) {
    m_point.cancel_route ();
    m_point.orbiting = false;
    m_point.target.reset ();
    m_point.last_click = -1.f * u::s;
    m_point.view.reset ();
    m_point.tap_x = m_point.tap_y = {};
    m_live_input.clear ();
    if (!enter)
      sand::end (logic ().m_sand);
    else if (!logic ().m_sand.digger.riding)
      sand_pointer (m_point.x, m_point.y);
    sync_pointer_capture ();
    if (m_renderer)
      m_renderer->reset_temporal_state ();
  }

  bool MoppeGame::sand_exit (points_t x, points_t y) const {
    return m_renderer && sand::Controls (m_renderer).exit (x, y);
  }

  void MoppeGame::draw_sand_hud (render::Renderer& r) {
    auto& ui = m_heads_up;
    auto& curves = ui.curves;
    const auto* font = ui.hud.font ();
    ui.dl.clear ();
    ui.text.clear ();
    if (!font || ui.hud.hidden ()) {
      r.draw_hud_text (ui.text);
      r.draw_hud (ui.dl);
      return;
    }
    const auto& play = logic ().m_sand;
    const auto riding = play.digger.riding;
    const sand::Controls controls (&r);
    const auto width = controls.width;
    const auto exit = m_cursor && controls.exit (m_cursor->x, m_cursor->y);
    const auto change = m_cursor && controls.change (m_cursor->x, m_cursor->y);
    const auto over = riding && m_cursor
                        ? controls.lever (m_cursor->x, m_cursor->y)
                        : std::nullopt;
    curves.clear ();
    const auto label = [&] (points_t x,
                            points_t y,
                            std::string line,
                            bool highlighted,
                            points_t slot = {},
                            bool selected = false) {
      render::TextStyle style;
      const auto pad = slot > points_t {};
      style.size = pad ? 15.5f : 17.f;
      const auto ideal = font->measure (line, style) * u::pt;
      const auto max = pad ? slot - 19.f * u::pt
                       : riding && y == controls.top && x == controls.middle
                         ? width - 347.f * u::pt
                         : width - 58.f * u::pt;
      if (ideal > max)
        style.size *= std::max (.51f, scalar_value (max / ideal));
      const auto radius =
        pad ? std::min (27.f * u::pt, slot * .445f) : 18.f * u::pt;
      const auto half =
        pad ? std::max (.125f * u::pt, slot / 2.f - radius - 3.f * u::pt)
            : .5f * font->measure (line, style) * u::pt;
      curves.add_line (points_value (x - half),
                       points_value (y),
                       points_value (x + half),
                       points_value (y),
                       points_value (radius),
                       selected      ? DisplayColor (.016f, .32f, .223f)
                       : highlighted ? DisplayColor (.085f, .213f, .20f)
                                     : DisplayColor (.032f, .085f, .088f),
                       selected ? .99f : .89f,
                       {},
                       0,
                       0,
                       0,
                       DisplayColor (.96f, .83f, .50f),
                       highlighted ? 1.f : .53f,
                       highlighted ? 2.f : .9f);
      ui.hud.draw_shaded (ui.text,
                          x,
                          y + (pad ? 15.5f : .33f * style.size) * u::pt,
                          line,
                          style,
                          render::TextAlign::Center);
    };
    const bool touch = platform::touch_controls ();
    if (const auto& p = play.country; p.active) {
      country_badge (curves, ui.text, *font, controls.country_goal (), p);
      const auto& c = p.course;
      const bool sticks = c.crossing == country::bridge &&
                          c.planks < country::bank - country::dock - 1;
      const bool lift = c.crossing == country::ferry || c.lifting;
      const std::array names { "Back",
                               "Ride",
                               "Jump",
                               "Swing",
                               "Swing",
                               lift       ? (c.lifting ? "Lower" : "Lift")
                               : sticks   ? (c.loaded ? "Lay" : "Plank")
                               : c.loaded ? "Tip"
                                          : "Dig",
                               "Flag",
                               "Hose",
                               p.driving ? (p.count ? "Pass" : "Ride")
                                         : "Digger",
                               "Again",
                               "View",
                               "Retry",
                               "Leave" };
      constexpr std::array keys { "Left",  "Right", "Up", "A",   "D",
                                  "Space", "Down",  "H",  "Tab", "Enter",
                                  "C",     "R",     "Esc" };
      constexpr std::array deck { "Left", "Right", "A",  "L1", "R1",
                                  "Y",    "Down",  "L3", "X",  "R3",
                                  "Up",   "L2",    "B" };
      static_assert (keys.size () == sand::country_keys.size () &&
                     deck.size () == sand::country_pad_keys.size ());
      const std::array selected { p.back,         p.go,
                                  p.held,         p.left,
                                  p.right,        c.stroke > seconds_t {},
                                  p.bike.waiting, c.hose,
                                  false,          false,
                                  p.wide,         false,
                                  false };
      const int hover =
        m_cursor ? controls.country_button (m_cursor->x, m_cursor->y) : -1;
      for (int i = 0; i <= country::leave; ++i) {
        if (!country::available (p, i))
          continue;
        const auto [centre, y, slot] = controls.country_pad (i);
        const bool keyed = !touch && slot >= 60.f * u::pt;
        const auto key = ui.using_gamepad ? deck[i] : keys[i];
        label (centre,
               y,
               !touch && !keyed ? key : names[i],
               selected[i] || hover == i,
               slot,
               selected[i]);
        const auto x = keyed ? centre - slot * .17f : centre;
        if (keyed)
          shared::menu_label (*font,
                              ui.text,
                              centre + 13.f * u::pt,
                              y - 9.f * u::pt,
                              key,
                              15.f * u::pt,
                              slot - 40.f * u::pt,
                              DisplayColor (1.f, .84f, .5f));
        const auto line = [&] (int a, int b, int d, int e) {
          curves.add_line (points_value (x) + a,
                           points_value (y) - 9 + b,
                           points_value (x) + d,
                           points_value (y) - 9 + e,
                           1.6f,
                           DisplayColor (1, .84f, .5f),
                           1.f);
        };
        if (i == country::scoop && lift) {
          lever_icon (curves,
                      c.lifting ? SandLever::lower : SandLever::raise,
                      x,
                      y - 9.f * u::pt,
                      false);
          line (-9, 10, 9, 10);
        } else if (i == country::scoop && sticks) {
          line (-10, 5, 10, 5);
          line (-10, 9, 10, 9);
          const int s = c.loaded ? 1 : -1;
          line (0, -4 - 5 * s, 0, -4 + 5 * s);
          for (int d : { -5, 5 })
            line (d, -4, 0, -4 + 5 * s);
        } else if (i < country::signal) {
          const std::array icons { SandLever::left,  SandLever::right,
                                   SandLever::raise, SandLever::left,
                                   SandLever::right, SandLever::scoop };
          lever_icon (curves, icons[i], x, y - 9.f * u::pt, c.loaded);
        } else if (i == country::signal) {
          line (-6, 8, -6, -8);
          line (-6, -8, 7, -4);
          line (7, -4, -6, 0);
        } else if (i == country::tap) {
          line (-9, 6, -9, -3);
          line (-9, -3, 0, -6);
          line (0, -6, 7, -1);
          line (7, 3, 7, 6);
        } else if (i == country::swap) {
          line (-9, -4, 9, -4);
          line (5, -8, 9, -4);
          line (9, 4, -9, 4);
          line (-5, 8, -9, 4);
        } else if (i == country::view) {
          for (int s : { -1, 1 }) {
            line (-10, 0, 0, s * 6);
            line (0, s * 6, 10, 0);
          }
          line (0, -1, 0, 1);
        } else if (i == country::leave) {
          line (-6, -6, 6, 6);
          line (6, -6, -6, 6);
        } else {
          line (-8, -5, 6, -5);
          line (6, -5, 6, 6);
          line (6, 6, -6, 6);
          line (-8, -5, -4, -9);
          line (-8, -5, -4, 0);
        }
      }
      r.draw_hud_curves (curves);
      r.draw_hud_text (ui.text);
      r.draw_hud (ui.dl);
      if (m_cursor) {
        curves.clear ();
        append_cursor (curves,
                       m_cursor->x,
                       m_cursor->y,
                       country::available (p, hover) ? CursorCue::choose
                                                     : CursorCue::point,
                       {});
        r.draw_hud_curves (curves);
      }
      return;
    }
    label (controls.exit_at,
           controls.top,
           riding && !touch ? "Leave  F" : "Leave  ×",
           exit);
    label (controls.change_at,
           controls.top,
           play.crew.catching && play.castle.cheer > seconds_t {} ? "3 towers!"
           : play.crew.catching && play.castle.towers == 3        ? "Knock down"
           : play.crew.catching
             ? (play.bucket.load >= SandCastle::mould ? "Build tower" : "Catch")
           : play.crew.paired ? (touch ? "Pass seat" : "Pass seat  Tab")
           : riding           ? "Hand tools"
           : touch            ? "Ride digger"
                              : "Ride digger  F",
           change);
    auto hint = std::string (sand::hint (play));
    if (!play.natural && (riding || play.crew.catching))
      hint = std::to_string (play.castle.towers) + "/3   " + hint;
    if (!riding) {
      label (controls.middle, controls.bottom, hint, false);
    } else {
      const auto& d = play.digger;
      const bool loaded = d.load > cubic_meters_t {};
      if (width > 650.f * u::pt)
        label (controls.middle, controls.top, hint, false);
      else if (controls.bottom > 335.f * u::pt)
        label (controls.middle, controls.top + 45.f * u::pt, hint, false);
      const bool narrow = controls.pitch < 105.f * u::pt;
      const bool solo = !play.natural && !play.crew.paired;
      const bool again = solo && play.castle.towers == 3;
      const bool build = solo && play.bucket.load >= SandCastle::mould;
      const bool fill = loaded && sand::fill_pail (play);
      const std::array names =
        narrow || touch
          ? std::array { "Left",
                         "Right",
                         "Up",
                         "Down",
                         loaded ? "Tip" : "Dig",
                         solo && play.castle.cheer > seconds_t {} ? "3 towers!"
                         : again                                  ? "Knock down"
                         : build                                  ? "Build"
                         : fill                                   ? "Fill"
                                                                  : "Drop" }
          : std::array { "Left  A",
                         "Right  D",
                         "Lift  W",
                         "Lower  S",
                         loaded ? "Tip  Space" : "Dig  Space",
                         solo && play.castle.cheer > seconds_t {} ? "3 towers!"
                         : again ? "Knock down  R"
                         : build ? "Build  R"
                         : fill  ? "Fill  R"
                                 : "Drop  R" };
      for (std::size_t i = 0; i < names.size (); ++i) {
        const auto key = static_cast<SandLever> (i);
        label (controls.centre (key),
               controls.bottom,
               names[i],
               key == over || d.levers[i],
               controls.pitch,
               d.levers[i]);
        lever_icon (curves,
                    key,
                    controls.centre (key),
                    controls.bottom - 9.f * u::pt,
                    loaded);
      }
    }
    r.draw_hud_curves (curves);
    r.draw_hud_text (ui.text);
    // The native renderer flushes queued glyphs with the next HUD pass.
    r.draw_hud (ui.dl);
    if (m_cursor) {
      curves.clear ();
      append_cursor (curves,
                     m_cursor->x,
                     m_cursor->y,
                     exit || change || over    ? CursorCue::choose
                     : logic ().m_sand.primary ? CursorCue::drag
                                               : CursorCue::point,
                     {});
      r.draw_hud_curves (curves);
    }
  }

  void MoppeGame::yard_camera (FrameViewInput& input,
                               aspect_ratio_t aspect) const {
    const auto& plot = m_places.riga.kalna;
    if (!plot)
      return;
    auto& camera = input.selected_camera;
    const auto& ride = logic ().m_riga.yard;
    if (logic ().m_sand.active) {
      input.hide_player = true;
      input.reveal_player = false;
      // Preserve the close focus and lens of a film insert.
      if (logic ().m_sand.digger.riding && input.capture_field_of_view &&
          m_capture_camera.lens (aspect))
        return;
      input.override_depth_of_field = FrameDepthOfField {};
      if (const auto& p = logic ().m_sand.country; p.active) {
        camera = country::camera (p, *plot, aspect);
        input.capture_field_of_view = camera.field_of_view;
        return;
      }
      camera = logic ().m_sand.digger.riding
                 ? sand::digger_camera (logic ().m_sand, *plot, aspect)
                 : sand::camera (*plot, aspect, logic ().m_sand.crew.catching);
    } else if (ride.sliding && !input.capture_field_of_view) {
      // The chase camera would back up into the playhouse at the lip.
      // Keep the rider and the whole runout in view from beside the slide.
      const auto deck = yard::platform (*plot);
      const auto view = yard::slide_view (ride.ride);
      camera.position = deck.world (view.eye);
      const auto look = deck.world (view.target);
      camera.forward = direction_of (look - camera.position);
      camera.eye_residual = {};
      camera.field_of_view = view.field;
      camera.view = Mat4::look_at (Vec3 (),
                                   direction_value (camera.forward),
                                   Vec3 (0, 1, 0)) *
                    Mat4::translation (-position_value (camera.position));
      input.reveal_player = true;
      input.hide_player = false;
    } else {
      return;
    }
    input.capture_field_of_view = camera.field_of_view;
  }
}
