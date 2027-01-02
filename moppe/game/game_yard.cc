#include <moppe/game/game.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/sand_controls.hh>
#include <moppe/game/yard_view.hh>
#include <moppe/shared/sand_play.hh>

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

  points_t sand::Controls::country_x (int i) const {
    return i < 6 ? middle + pitch * (i - 2.5f)
                 : middle + std::min (90.f * u::pt, width / 7) * (i - 9);
  }

  int sand::Controls::country_button (points_t x, points_t y) const {
    for (int i = 0; i < 13; ++i)
      if (abs (y - (i < 6 ? bottom : top)) < 27.f * u::pt &&
          abs (x - country_x (i)) <
            (i < 6 ? pitch : std::min (90.f * u::pt, width / 7)) / 2)
        return i;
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
      const auto& c = p.course;
      const bool sticks = c.crossing == country::bridge && c.planks < 10;
      const std::array names { "Back",
                               "Ride",
                               "Jump",
                               "Left",
                               "Right",
                               c.lifting                      ? "Set down"
                               : c.crossing == country::ferry ? "Lift"
                               : sticks   ? (c.loaded ? "Lay" : "Stick")
                               : c.loaded ? "Tip"
                                          : "Dig",
                               "Flag",
                               "Hose",
                               p.driving ? "Ride" : "Digger",
                               "Again",
                               "View",
                               "Retry",
                               "Leave" };
      const std::array keys { "Left",  "Right", "Up", "A",   "D",
                              "Space", "Down",  "H",  "Tab", "Enter",
                              "C",     "R",     "Esc" };
      const std::array selected {
        p.back,         p.go,    p.rise > speed_t {},
        p.left,         p.right, c.stroke > seconds_t {},
        p.bike.waiting, c.hose,  p.driving,
        false,          p.wide,  false,
        false
      };
      for (int i = 0; i < 13; ++i) {
        if (!country::available (p, i))
          continue;
        const auto x = controls.country_x (i);
        const auto y = i < 6 ? controls.bottom : controls.top;
        const auto slot =
          i < 6 ? controls.pitch : std::min (90.f * u::pt, width / 7);
        const auto caption =
          std::string (names[i]) +
          (touch || width < 640.f * u::pt ? "" : std::string ("  ") + keys[i]);
        label (x, y, caption, selected[i], slot, selected[i]);
        const auto line = [&] (int a, int b, int d, int e) {
          curves.add_line (points_value (x) + a,
                           points_value (y) - 9 + b,
                           points_value (x) + d,
                           points_value (y) - 9 + e,
                           1.6f,
                           DisplayColor (1, .84f, .5f),
                           1.f);
        };
        if (i < 6) {
          const std::array icons { SandLever::left,  SandLever::right,
                                   SandLever::raise, SandLever::left,
                                   SandLever::right, SandLever::scoop };
          lever_icon (curves, icons[i], x, y - 9.f * u::pt, c.loaded);
        } else if (i == 6) {
          line (-6, 8, -6, -8);
          line (-6, -8, 7, -4);
          line (7, -4, -6, 0);
        } else if (i == 7) {
          line (-9, 6, -9, -3);
          line (-9, -3, 0, -6);
          line (0, -6, 7, -1);
          line (7, 3, 7, 6);
        } else if (i == 8) {
          line (-9, -4, 9, -4);
          line (5, -8, 9, -4);
          line (9, 4, -9, 4);
          line (-5, 8, -9, 4);
        } else if (i == 10) {
          for (int s : { -1, 1 }) {
            line (-10, 0, 0, s * 6);
            line (0, s * 6, 10, 0);
          }
          line (0, -1, 0, 1);
        } else if (i == 12) {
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
        const int i = controls.country_button (m_cursor->x, m_cursor->y);
        append_cursor (curves,
                       m_cursor->x,
                       m_cursor->y,
                       country::available (p, i) ? CursorCue::choose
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
           riding  ? "Hand tools"
           : touch ? "Ride digger"
                   : "Ride digger  F",
           change);
    auto hint = std::string (sand::hint (play));
    if (!riding) {
      label (controls.middle, controls.bottom, hint, false);
    } else {
      const auto& d = play.digger;
      const bool loaded = d.load > cubic_meters_t {};
      if (loaded && width > 750.f * u::pt) {
        const auto dl = static_cast<int> (
          scalar_value (d.load / (.0001f * u::m * u::m * u::m)) + .5f);
        hint = std::to_string (dl / 10) + "." + std::to_string (dl % 10) +
               " L    " + hint;
      }
      if (width > 650.f * u::pt)
        label (controls.middle, controls.top, hint, false);
      else if (controls.bottom > 335.f * u::pt)
        label (controls.middle, controls.top + 45.f * u::pt, hint, false);
      const bool narrow = controls.pitch < 105.f * u::pt;
      const std::array names =
        narrow || touch
          ? std::array { "Left", "Right", "Up", "Down", loaded ? "Tip" : "Dig",
                         "Drop" }
          : std::array { "Left  A",
                         "Right  D",
                         "Lift  W",
                         "Lower  S",
                         loaded ? "Tip  Space" : "Dig  Space",
                         "Drop  R" };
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
                 : sand::camera (*plot, aspect);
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
