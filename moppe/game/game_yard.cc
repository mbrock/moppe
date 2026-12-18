#include <moppe/game/game.hh>
#include <moppe/game/riga_play.hh>
#include <moppe/game/sand_play.hh>
#include <moppe/game/yard_view.hh>

#include <algorithm>
#include <string>

namespace moppe::game {
  void MoppeGame::sand_pointer (points_t x, points_t y) {
    if (!m_renderer)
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
    m_live_input.clear ();
    if (enter)
      sand_pointer (m_point.x, m_point.y);
    else
      sand::end (logic ().m_sand);
    sync_pointer_capture ();
    if (m_renderer)
      m_renderer->reset_temporal_state ();
  }

  bool MoppeGame::sand_exit (points_t x, points_t y) const {
    if (!m_renderer)
      return false;
    const auto safe = platform::safe_insets ();
    const auto edge = display_points (m_renderer->width_pts ()) - safe.right;
    return abs (x - (edge - 67.f * u::pt)) < 56.f * u::pt &&
           abs (y - (safe.top + 31.f * u::pt)) < 22.f * u::pt;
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
    const auto w = display_points (r.width_pts ());
    const auto h = display_points (r.height_pts ());
    const auto safe = platform::safe_insets ();
    const auto right = w - safe.right;
    const auto exit_x = right - 67.f * u::pt;
    const auto exit_y = safe.top + 31.f * u::pt;
    const auto over = m_cursor && sand_exit (m_cursor->x, m_cursor->y);
    const auto width = right - safe.left;
    curves.clear ();
    const auto label =
      [&] (points_t x, points_t y, std::string line, bool highlighted) {
        render::TextStyle style;
        style.size = 17.f;
        const auto ideal = font->measure (line, style) * u::pt;
        if (ideal > width - 58.f * u::pt)
          style.size *=
            std::max (.51f, scalar_value ((width - 58.f * u::pt) / ideal));
        const auto half = .5f * font->measure (line, style) * u::pt;
        curves.add_line (points_value (x - half),
                         points_value (y),
                         points_value (x + half),
                         points_value (y),
                         18.f,
                         DisplayColor (.032f, .085f, .088f),
                         .89f,
                         {},
                         0,
                         0,
                         0,
                         DisplayColor (.96f, .83f, .50f),
                         highlighted ? 1.f : .53f,
                         highlighted ? 2.f : .9f);
        ui.hud.draw_shaded (ui.text,
                            x,
                            y + .33f * style.size * u::pt,
                            line,
                            style,
                            render::TextAlign::Center);
      };
    label (exit_x, exit_y, "Leave  ×", over);
    label (safe.left + width / 2.f,
           h - safe.bottom - 34.f * u::pt,
           std::string (sand::hint (logic ().m_sand)),
           false);
    r.draw_hud_curves (curves);
    r.draw_hud_text (ui.text);
    // The native renderer flushes queued glyphs with the next HUD pass.
    r.draw_hud (ui.dl);
    if (m_cursor) {
      curves.clear ();
      append_cursor (curves,
                     m_cursor->x,
                     m_cursor->y,
                     over                      ? CursorCue::choose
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
      camera = sand::camera (*plot, aspect);
      input.override_depth_of_field = FrameDepthOfField {};
      input.hide_player = true;
      input.reveal_player = false;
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
