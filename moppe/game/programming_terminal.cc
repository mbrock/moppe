#include <moppe/game/phone.hh>
#include <moppe/game/programming_terminal.hh>

#include <moppe/gfx/signal.hh>
#include <moppe/terrain/torus.hh>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace moppe::game {
  namespace {
    namespace programming_terminal_parts {
      constexpr radians_t quarter_turn = 1.5707963f * u::rad;
      constexpr radians_t full_turn = 6.2831853f * u::rad;
      constexpr degrees_t circle_deg = 360.0f * u::deg;
      constexpr opacity_t op1 = 1.0f * opacity[one];

      // Nordic dark mission-control palette.
      constexpr DisplayColor bezel_bg (0.06f, 0.08f, 0.11f);
      constexpr DisplayColor bezel_rim (0.24f, 0.42f, 0.48f);
      constexpr DisplayColor screen_bg (0.03f, 0.05f, 0.08f);
      constexpr DisplayColor panel_bg (0.06f, 0.09f, 0.13f);
      constexpr DisplayColor panel_hi (0.10f, 0.15f, 0.21f);
      constexpr DisplayColor scope_bg (0.02f, 0.07f, 0.07f);
      constexpr DisplayColor scope_grid (0.12f, 0.42f, 0.36f);
      constexpr DisplayColor radar_green (0.22f, 0.96f, 0.72f);
      constexpr DisplayColor radar_cyan (0.24f, 0.88f, 1.00f);
      constexpr DisplayColor accent_amber (1.00f, 0.76f, 0.26f);
      constexpr DisplayColor accent_coral (1.00f, 0.38f, 0.28f);
      constexpr DisplayColor btn_bg (0.10f, 0.16f, 0.22f);
      constexpr DisplayColor btn_hover (0.15f, 0.26f, 0.35f);
      constexpr DisplayColor btn_active (0.12f, 0.42f, 0.38f);
      constexpr DisplayColor text_bright (0.94f, 0.98f, 0.99f);
      constexpr DisplayColor text_muted (0.60f, 0.72f, 0.78f);
      constexpr DisplayColor text_dim (0.42f, 0.54f, 0.60f);

      struct Rect {
        points_t x = 0.0f * u::pt;
        points_t y = 0.0f * u::pt;
        points_t w = 0.0f * u::pt;
        points_t h = 0.0f * u::pt;

        bool contains (points_t px, points_t py) const noexcept {
          return px >= x && px <= x + w && py >= y && py <= y + h;
        }
      };

      constexpr std::array<std::size_t, 2> board_rows { 4, 2 };

      struct OpsBoard {
        Rect panel;
        Rect next;
        Rect row (std::size_t i, std::size_t count) const {
          const points_t h =
            (panel.h - 44.f * u::pt) / static_cast<float> (count);
          return { panel.x + 8.f * u::pt,
                   panel.y + 36.f * u::pt + static_cast<float> (i) * h,
                   panel.w - 16.f * u::pt,
                   h - 2.f * u::pt };
        }
      };

      using BoardContacts = std::array<std::vector<const RadarContact*>, 2>;

      BoardContacts ops_contacts (const TerminalContext& ctx) {
        BoardContacts boards;
        for (const auto& c : ctx.contacts) {
          if (c.id.starts_with ("fire:"))
            boards[0].push_back (&c);
          else if (c.id.starts_with ("peer:"))
            boards[1].push_back (&c);
        }
        std::ranges::sort (boards[0], {}, &RadarContact::distance);
        return boards;
      }

      struct TerminalLayout {
        Rect frame;
        Rect screen;
        Rect top_bar;
        std::array<Rect, 5> tabs;
        Rect close_btn;
        Rect body;
        // Radar tab regions.
        points_t scope_cx = 0.0f * u::pt;
        points_t scope_cy = 0.0f * u::pt;
        points_t scope_r = 100.0f * u::pt;
        std::array<Rect, 5> cat_btns;
        std::array<Rect, 4> range_btns;
        Rect detail_card;
        Rect track_btn;
        Rect ping_btn;
        Rect clear_btn;
        Rect list_box;
        points_t list_row_h = 28.0f * u::pt;
        int visible_rows = 8;
        std::array<OpsBoard, 2> boards;
        Rect outlook, radio, station;
        Rect dispatch_btn, status_btn, release_btn;
        std::array<Rect, 4> dish_btns;
        std::array<Rect, 3> base_btns;
        // Shell tab regions.
        Rect shell_log;
        std::array<Rect, 6> shell_chips;
        Rect shell_prompt;
        // Snake tab regions.
        Rect snake_board;
        Rect snake_restart_btn;
        Rect snake_pause_btn;
      };

      TerminalLayout compute_layout (points_t width, points_t height) noexcept {
        TerminalLayout l;
        const points_t fw =
          std::clamp (width * 0.80f, 640.0f * u::pt, 980.0f * u::pt);
        const points_t fh =
          std::clamp (height * 0.82f, 440.0f * u::pt, 650.0f * u::pt);
        const points_t fx = 0.5f * (width - fw);
        const points_t fy = 0.5f * (height - fh);
        l.frame = { fx, fy, fw, fh };
        const points_t bezel = 10.0f * u::pt;
        l.screen = {
          fx + bezel, fy + bezel, fw - 2.0f * bezel, fh - 2.0f * bezel
        };
        l.top_bar = { l.screen.x, l.screen.y, l.screen.w, 42.0f * u::pt };

        const points_t close_w = 72.0f * u::pt;
        const points_t btn_h = 26.0f * u::pt;
        const points_t bar_y = l.top_bar.y + 0.5f * (l.top_bar.h - btn_h);
        l.close_btn = { l.top_bar.x + l.top_bar.w - close_w - 10.0f * u::pt,
                        bar_y,
                        close_w,
                        btn_h };

        const points_t tab_x0 = l.top_bar.x + 210.0f * u::pt;
        const points_t tab_gap = 6.0f * u::pt;
        const points_t tab_avail =
          std::max (200.0f * u::pt,
                    l.close_btn.x - 12.0f * u::pt - tab_x0 - 4.0f * tab_gap);
        const points_t tab_w = std::min (118.0f * u::pt, tab_avail * 0.2f);
        for (int i = 0; i < 5; ++i)
          l.tabs[static_cast<std::size_t> (i)] = {
            tab_x0 + static_cast<float> (i) * (tab_w + tab_gap),
            bar_y,
            tab_w,
            btn_h
          };

        const points_t pad = 12.0f * u::pt;
        l.body = { l.screen.x + pad,
                   l.top_bar.y + l.top_bar.h + pad,
                   l.screen.w - 2.0f * pad,
                   l.screen.h - l.top_bar.h - 2.0f * pad };

        // --- Radar tab layout ---
        const points_t left_w = l.body.w * 0.52f;
        const points_t ctrl_h = 66.0f * u::pt;
        const points_t scope_h = l.body.h - ctrl_h - 8.0f * u::pt;
        l.scope_r =
          std::max (56.0f * u::pt, 0.42f * std::min (left_w, scope_h));
        l.scope_cx = l.body.x + 0.5f * left_w;
        l.scope_cy = l.body.y + 0.5f * scope_h;

        const points_t cat_y = l.body.y + l.body.h - ctrl_h + 4.0f * u::pt;
        const points_t cat_gap = 5.0f * u::pt;
        const points_t cat_w = (left_w - 4.0f * cat_gap) / 5.0f;
        for (int i = 0; i < 5; ++i)
          l.cat_btns[static_cast<std::size_t> (i)] = {
            l.body.x + static_cast<float> (i) * (cat_w + cat_gap),
            cat_y,
            cat_w,
            26.0f * u::pt
          };

        const points_t rng_y = cat_y + 32.0f * u::pt;
        const points_t rng_w = (left_w - 3.0f * cat_gap) / 4.0f;
        for (int i = 0; i < 4; ++i)
          l.range_btns[static_cast<std::size_t> (i)] = {
            l.body.x + static_cast<float> (i) * (rng_w + cat_gap),
            rng_y,
            rng_w,
            24.0f * u::pt
          };

        const points_t right_x = l.body.x + left_w + 12.0f * u::pt;
        const points_t right_w = l.body.w - left_w - 12.0f * u::pt;
        const points_t card_h = 136.0f * u::pt;
        l.detail_card = { right_x, l.body.y, right_w, card_h };
        const points_t act_y = l.detail_card.y + card_h - 36.0f * u::pt;
        const points_t act_gap = 6.0f * u::pt;
        const points_t act_w =
          (right_w - 20.0f * u::pt - 2.0f * act_gap) / 3.0f;
        l.track_btn = { right_x + 10.0f * u::pt, act_y, act_w, 26.0f * u::pt };
        l.ping_btn = {
          l.track_btn.x + act_w + act_gap, act_y, act_w, 26.0f * u::pt
        };
        l.clear_btn = {
          l.ping_btn.x + act_w + act_gap, act_y, act_w, 26.0f * u::pt
        };

        const points_t list_y = l.detail_card.y + card_h + 10.0f * u::pt;
        const points_t list_h =
          std::max (80.0f * u::pt, l.body.y + l.body.h - list_y);
        l.list_box = { right_x, list_y, right_w, list_h };
        l.list_row_h = 28.0f * u::pt;
        const points_t rows_avail =
          std::max (0.0f * u::pt, list_h - 30.0f * u::pt);
        l.visible_rows =
          std::max (1,
                    static_cast<int> (points_value (rows_avail) /
                                      points_value (l.list_row_h)));

        // Ops: two paged lists and a common dispatch desk.
        const points_t gutter = 10.f * u::pt;
        const points_t cw = (l.body.w - gutter) * .5f;
        const points_t cx = l.body.x + cw + gutter;
        const points_t row_h = (l.body.h - gutter - 88.f * u::pt) / 6.f;
        points_t top = l.body.y;
        for (std::size_t i = 0; i < l.boards.size (); ++i) {
          auto& b = l.boards[i];
          b.panel = { l.body.x,
                      top,
                      cw,
                      44.f * u::pt +
                        row_h * static_cast<float> (board_rows[i]) };
          b.next = { l.body.x + cw - 88.f * u::pt,
                     top + 7.f * u::pt,
                     78.f * u::pt,
                     22.f * u::pt };
          top += b.panel.h + gutter;
        }
        const points_t ch = (l.body.h - 2.f * gutter) / 3.f;
        l.outlook = { cx, l.body.y, cw, ch };
        l.radio = { cx, l.body.y + ch + gutter, cw, ch };
        l.station = { cx, l.radio.y + ch + gutter, cw, ch };
        const points_t bh = std::min (36.f * u::pt, (ch - 52.f * u::pt) * .5f);
        const auto button_row = [&] (auto& buttons, points_t y) {
          const auto step =
            (cw - 16.f * u::pt) / static_cast<float> (buttons.size ());
          for (std::size_t i = 0; i < buttons.size (); ++i)
            buttons[i] = { cx + 11.f * u::pt + static_cast<float> (i) * step,
                           y,
                           step - 6.f * u::pt,
                           bh };
        };
        const auto by = l.station.y + .5f * ch + 11.f * u::pt;
        button_row (l.dish_btns, by - bh - 7.f * u::pt);
        button_row (l.base_btns, by);
        const auto send_y = l.radio.y + ch - bh - 10.f * u::pt;
        l.dispatch_btn = { cx + 11.f * u::pt, send_y, cw * .40f, bh };
        l.release_btn = {
          cx + cw * .40f + 17.f * u::pt, send_y, cw * .22f, bh
        };
        l.status_btn = {
          cx + cw * .62f + 23.f * u::pt, send_y, cw * .38f - 34.f * u::pt, bh
        };

        // --- Shell tab layout ---
        const points_t prompt_h = 34.0f * u::pt;
        const points_t chip_h = 26.0f * u::pt;
        l.shell_prompt = {
          l.body.x, l.body.y + l.body.h - prompt_h, l.body.w, prompt_h
        };
        const points_t chip_y = l.shell_prompt.y - chip_h - 8.0f * u::pt;
        const points_t chip_gap = 6.0f * u::pt;
        const points_t chip_w = (l.body.w - 5.0f * chip_gap) / 6.0f;
        for (int i = 0; i < 6; ++i)
          l.shell_chips[static_cast<std::size_t> (i)] = {
            l.body.x + static_cast<float> (i) * (chip_w + chip_gap),
            chip_y,
            chip_w,
            chip_h
          };
        l.shell_log = { l.body.x,
                        l.body.y,
                        l.body.w,
                        std::max (80.0f * u::pt,
                                  chip_y - l.body.y - 8.0f * u::pt) };

        // --- Snake tab layout ---
        const points_t hdr_h = 44.0f * u::pt;
        const points_t avail_w = l.body.w - 24.0f * u::pt;
        const points_t avail_h = l.body.h - hdr_h - 28.0f * u::pt;
        const points_t cell =
          std::floor (std::min (points_value (avail_w) / 22.0f,
                                points_value (avail_h) / 14.0f)) *
          u::pt;
        const points_t bw = cell * 22.0f;
        const points_t board_h = cell * 14.0f;
        l.snake_board = { l.body.x + 0.5f * (l.body.w - bw),
                          l.body.y + hdr_h + 0.5f * (avail_h - board_h),
                          bw,
                          board_h };
        l.snake_restart_btn = { l.body.x + l.body.w - 190.0f * u::pt,
                                l.body.y + 6.0f * u::pt,
                                90.0f * u::pt,
                                28.0f * u::pt };
        l.snake_pause_btn = { l.body.x + l.body.w - 92.0f * u::pt,
                              l.body.y + 6.0f * u::pt,
                              88.0f * u::pt,
                              28.0f * u::pt };
        return l;
      }

      void setup_quads (render::DrawList& dl) {
        render::DrawState state;
        state.blend = true;
        state.depth_test = false;
        state.depth_write = false;
        state.cull = false;
        dl.state (state);
        dl.set_texture (nullptr);
        dl.lit (false);
        dl.fogged (false);
      }

      void restore_state (render::DrawList& dl) {
        dl.state (render::DrawState ());
        dl.lit (true);
        dl.fogged (true);
        dl.color (1.0f, 1.0f, 1.0f, 1.0f);
      }

      void fill_rect (render::DrawList& dl,
                      const Rect& r,
                      DisplayColor c,
                      opacity_t alpha) {
        if (r.w <= 0.0f * u::pt || r.h <= 0.0f * u::pt)
          return;
        dl.color (c.red, c.green, c.blue, alpha.numerical_value_in (one));
        dl.begin (render::Prim::Quads);
        dl.vertex (points_value (r.x), points_value (r.y));
        dl.vertex (points_value (r.x + r.w), points_value (r.y));
        dl.vertex (points_value (r.x + r.w), points_value (r.y + r.h));
        dl.vertex (points_value (r.x), points_value (r.y + r.h));
        dl.end ();
      }

      void stroke_rect (render::DrawList& dl,
                        const Rect& r,
                        DisplayColor c,
                        opacity_t alpha,
                        points_t thick = 1.0f * u::pt) {
        dl.color (c.red, c.green, c.blue, alpha.numerical_value_in (one));
        dl.line (points_value (r.x),
                 points_value (r.y),
                 points_value (r.x + r.w),
                 points_value (r.y),
                 points_value (thick));
        dl.line (points_value (r.x + r.w),
                 points_value (r.y),
                 points_value (r.x + r.w),
                 points_value (r.y + r.h),
                 points_value (thick));
        dl.line (points_value (r.x + r.w),
                 points_value (r.y + r.h),
                 points_value (r.x),
                 points_value (r.y + r.h),
                 points_value (thick));
        dl.line (points_value (r.x),
                 points_value (r.y + r.h),
                 points_value (r.x),
                 points_value (r.y),
                 points_value (thick));
      }

      void fill_rounded_rect (render::DrawList& dl,
                              const Rect& r,
                              points_t radius,
                              DisplayColor c,
                              opacity_t alpha) {
        const points_t rad = std::min (radius, 0.5f * std::min (r.w, r.h));
        if (rad <= 0.5f * u::pt) {
          fill_rect (dl, r, c, alpha);
          return;
        }
        constexpr int arc_steps = 5;
        std::array<std::pair<points_t, points_t>, 4 * (arc_steps + 1)> ring {};
        std::size_t count = 0;
        const points_t cx_c[4] = {
          r.x + r.w - rad, r.x + r.w - rad, r.x + rad, r.x + rad
        };
        const points_t cy_c[4] = {
          r.y + rad, r.y + r.h - rad, r.y + r.h - rad, r.y + rad
        };
        const radians_t start_ang[4] = {
          -quarter_turn, 0.0f * u::rad, quarter_turn, 2.0f * quarter_turn
        };
        for (int corner = 0; corner < 4; ++corner) {
          for (int s = 0; s <= arc_steps; ++s) {
            const radians_t a =
              start_ang[corner] +
              quarter_turn * (static_cast<float> (s) / arc_steps);
            ring[count++] = { cx_c[corner] + rad * libm::cos (a),
                              cy_c[corner] + rad * libm::sin (a) };
          }
        }
        const points_t mx = r.x + 0.5f * r.w;
        const points_t my = r.y + 0.5f * r.h;
        dl.color (c.red, c.green, c.blue, alpha.numerical_value_in (one));
        dl.begin (render::Prim::Triangles);
        for (std::size_t i = 0; i < count; ++i) {
          const auto& p0 = ring[i];
          const auto& p1 = ring[(i + 1) % count];
          dl.vertex (points_value (mx), points_value (my));
          dl.vertex (points_value (p0.first), points_value (p0.second));
          dl.vertex (points_value (p1.first), points_value (p1.second));
        }
        dl.end ();
      }

      void fill_circle (render::DrawList& dl,
                        points_t cx,
                        points_t cy,
                        points_t radius,
                        DisplayColor c,
                        opacity_t alpha,
                        int segs = 28) {
        dl.color (c.red, c.green, c.blue, alpha.numerical_value_in (one));
        dl.begin (render::Prim::Triangles);
        for (int i = 0; i < segs; ++i) {
          const radians_t a0 = full_turn * (static_cast<float> (i) / segs);
          const radians_t a1 = full_turn * (static_cast<float> (i + 1) / segs);
          dl.vertex (points_value (cx), points_value (cy));
          dl.vertex (points_value (cx + radius * libm::cos (a0)),
                     points_value (cy + radius * libm::sin (a0)));
          dl.vertex (points_value (cx + radius * libm::cos (a1)),
                     points_value (cy + radius * libm::sin (a1)));
        }
        dl.end ();
      }

      void stroke_circle (render::DrawList& dl,
                          points_t cx,
                          points_t cy,
                          points_t radius,
                          DisplayColor c,
                          opacity_t alpha,
                          points_t thick = 1.0f * u::pt,
                          int segs = 48) {
        dl.color (c.red, c.green, c.blue, alpha.numerical_value_in (one));
        for (int i = 0; i < segs; ++i) {
          const radians_t a0 = full_turn * (static_cast<float> (i) / segs);
          const radians_t a1 = full_turn * (static_cast<float> (i + 1) / segs);
          dl.line (points_value (cx + radius * libm::cos (a0)),
                   points_value (cy + radius * libm::sin (a0)),
                   points_value (cx + radius * libm::cos (a1)),
                   points_value (cy + radius * libm::sin (a1)),
                   points_value (thick));
        }
      }

      render::TextStyle make_style (points_t size,
                                    DisplayColor color,
                                    opacity_t alpha = op1,
                                    bool tabular = false) {
        render::TextStyle st;
        st.size = points_value (size);
        st.red = color.red;
        st.green = color.green;
        st.blue = color.blue;
        st.alpha = alpha.numerical_value_in (one);
        st.tabular_figures = tabular;
        return st;
      }

      void draw_button (render::DrawList& dl,
                        render::TextList& text,
                        const render::Font* font,
                        const Rect& r,
                        std::string_view label,
                        bool hovered,
                        bool active,
                        DisplayColor accent = radar_cyan) {
        const DisplayColor bg =
          active ? btn_active : (hovered ? btn_hover : btn_bg);
        fill_rounded_rect (dl, r, 5.0f * u::pt, bg, 0.96f * opacity[one]);
        if (active || hovered)
          stroke_rect (dl,
                       r,
                       accent,
                       (active ? 0.95f : 0.65f) * opacity[one],
                       1.2f * u::pt);
        else
          stroke_rect (dl, r, bezel_rim, 0.35f * opacity[one], 1.0f * u::pt);
        if (font) {
          const render::TextStyle st =
            make_style (12.0f * u::pt, active ? text_bright : text_bright, op1);
          font->draw (text,
                      points_value (r.x + 0.5f * r.w),
                      points_value (r.y + 0.5f * r.h + 4.5f * u::pt),
                      label,
                      st,
                      render::TextAlign::Center);
        }
      }

      std::string format_distance (meters_t d) {
        char buf[32];
        if (d >= 1000.0f * u::m)
          std::snprintf (
            buf, sizeof (buf), "%.2f km", meters_value (d) * 0.001f);
        else
          std::snprintf (buf,
                         sizeof (buf),
                         "%d m",
                         static_cast<int> (std::lround (meters_value (d))));
        return buf;
      }

      std::string format_bearing (degrees_t bearing) {
        char buf[32];
        const int deg = ((static_cast<int> (
                            std::lround (bearing.numerical_value_in (u::deg))) %
                          360) +
                         360) %
                        360;
        std::snprintf (buf,
                       sizeof (buf),
                       "%s %03d°",
                       ProgrammingTerminal::cardinal_label (bearing),
                       deg);
        return buf;
      }

      std::string format_clock (hours_t clock_hours) {
        if (!std::isfinite (clock_hours.numerical_value_in (u::h)))
          return "00:00";
        const int total_min =
          ((static_cast<int> (
              std::floor (clock_hours.numerical_value_in (u::h) * 60.0f)) %
            1440) +
           1440) %
          1440;
        char buf[16];
        std::snprintf (
          buf, sizeof (buf), "%02d:%02d", total_min / 60, total_min % 60);
        return buf;
      }

      const char* outlook_name (std::optional<SkyKind> kind) {
        return kind ? sky_kind_name (*kind) : "fixed";
      }

      void weather_symbol (render::DrawList& dl,
                           SkyKind kind,
                           hours_t when,
                           points_t x,
                           points_t y,
                           DisplayColor bg) {
        if (kind == SkyKind::clear || kind == SkyKind::fair) {
          // The game's almanac is set at the equinox.
          const hours_t hour =
            std::fmod (when.numerical_value_in (u::h), 24.f) * u::h;
          const bool night = hour < 6.f * u::h || hour >= 18.f * u::h;
          fill_circle (
            dl, x, y, 8.f * u::pt, night ? text_bright : accent_amber, op1);
          if (night)
            fill_circle (
              dl, x + 4.f * u::pt, y - 3.f * u::pt, 7.f * u::pt, bg, op1);
          else
            stroke_circle (
              dl, x, y, 11.f * u::pt, accent_amber, .6f * opacity[one]);
          if (kind == SkyKind::clear)
            return;
          x += 6.f * u::pt;
          y += 6.f * u::pt;
        }
        if (kind == SkyKind::mist) {
          for (int i : { -1, 0, 1 })
            fill_rect (dl,
                       { x - (i ? 9.f : 13.f) * u::pt,
                         y + i * 5.f * u::pt,
                         (i ? 18.f : 26.f) * u::pt,
                         2.f * u::pt },
                       text_muted,
                       op1);
          return;
        }
        if (kind >= SkyKind::drizzle) {
          y -= 4.f * u::pt;
          for (int i : { -1, 0, 1 })
            fill_rect (dl,
                       { x + i * 6.f * u::pt,
                         y + 8.f * u::pt,
                         2.f * u::pt,
                         (kind == SkyKind::drizzle ? 2.f : 5.f) * u::pt },
                       kind == SkyKind::storm ? accent_coral : radar_cyan,
                       op1);
        }
        for (int i : { -1, 0, 1 })
          fill_circle (dl,
                       x + i * 7.f * u::pt,
                       y - (i ? 0.f : 2.f) * u::pt,
                       (i ? 5.f : 7.f) * u::pt,
                       text_muted,
                       op1);
        fill_rect (dl,
                   { x - 7.f * u::pt, y, 14.f * u::pt, 5.f * u::pt },
                   text_muted,
                   op1);
      }

      const char* category_name (RadarCategory c) {
        switch (c) {
        case RadarCategory::all:
          return "All";
        case RadarCategory::vehicles:
          return "Vehicles";
        case RadarCategory::wildlife:
          return "Wildlife";
        case RadarCategory::places:
          return "Places";
        case RadarCategory::nature:
          return "Nature";
        }
        return "All";
      }

      std::string to_lower (std::string_view s) {
        std::string out;
        out.reserve (s.size ());
        for (unsigned char ch : s)
          out.push_back (static_cast<char> (std::tolower (ch)));
        return out;
      }

      std::string trim (std::string_view s) {
        std::size_t a = 0;
        while (a < s.size () &&
               std::isspace (static_cast<unsigned char> (s[a])))
          ++a;
        std::size_t b = s.size ();
        while (b > a && std::isspace (static_cast<unsigned char> (s[b - 1])))
          --b;
        return std::string (s.substr (a, b - a));
      }

      // Convert compass degrees (0 = North/-Z, 90 = East/+X) to screen angle
      // (radians, 0 = right/+X, +pi/2 = down/+Y).
      radians_t compass_to_screen_rad (degrees_t bearing) {
        return (bearing - 90.0f * u::deg).in (u::rad);
      }

      // Positive angular lag (0..360 deg) of `bearing` behind `sweep_deg`.
      degrees_t sweep_lag (degrees_t sweep_deg, degrees_t bearing) {
        degrees_t diff =
          std::fmod ((sweep_deg - bearing).numerical_value_in (u::deg),
                     360.0f) *
          u::deg;
        if (diff < 0.0f * u::deg)
          diff += circle_deg;
        return diff;
      }

      std::pair<points_t, points_t> blip_screen_pos (const RadarContact& c,
                                                     const TerminalLayout& l,
                                                     meters_t max_range) {
        const meters_t clamped_range = std::max (1.0f * u::m, max_range);
        const scale_factor_t nx = (x_of (c.offset_from_radar) / clamped_range)
                                    .numerical_value_in (one) *
                                  scale_factor[one];
        const scale_factor_t ny = (z_of (c.offset_from_radar) / clamped_range)
                                    .numerical_value_in (one) *
                                  scale_factor[one];
        const scale_factor_t r = std::hypot (nx.numerical_value_in (one),
                                             ny.numerical_value_in (one)) *
                                 scale_factor[one];
        const scale_factor_t scale =
          r > 0.94f * scale_factor[one]
            ? (0.94f / r.numerical_value_in (one)) * scale_factor[one]
            : 1.0f * scale_factor[one];
        return {
          l.scope_cx + l.scope_r * (nx.numerical_value_in (one) *
                                    scale.numerical_value_in (one)),
          l.scope_cy + l.scope_r * (ny.numerical_value_in (one) *
                                    scale.numerical_value_in (one)),
        };
      }

      constexpr std::array<const char*, 6> k_shell_chip_cmds {
        "help", "status", "scan", "forecast", "dispatch", "time",
      };
    }
  }

  ProgrammingTerminal::ProgrammingTerminal () {
    push_shell ("MoppeOS v4.2 // Programming House Mission Control",
                programming_terminal_parts::radar_cyan);
    push_shell ("3 rooftop radar dishes linked (Waveguide / 4.6m Dish / Mesh).",
                programming_terminal_parts::radar_green);
    push_shell ("Type 'help' or click a command below. Use [1]-[5] for apps.",
                programming_terminal_parts::text_muted);
    reset_snake ();
  }

  degrees_t
  ProgrammingTerminal::compass_bearing (const plan_displacement_t& offset) {
    // North is -Z, East is +X.
    const meters_t dx = x_of (offset);
    const meters_t dz = z_of (offset);
    if (libm::hypot (dx, dz) < 1e-4f * u::m)
      return 0.0f * u::deg;
    degrees_t deg = (std::atan2 (meters_value (dx), -meters_value (dz)) *
                     (180.0f / 3.14159265f)) *
                    u::deg;
    if (deg < 0.0f * u::deg)
      deg += 360.0f * u::deg;
    return deg;
  }

  const char* ProgrammingTerminal::cardinal_label (degrees_t bearing) {
    static constexpr std::array<const char*, 8> dirs {
      "N", "NE", "E", "SE", "S", "SW", "W", "NW",
    };
    const degrees_t deg =
      std::fmod (std::fmod (bearing.numerical_value_in (u::deg), 360.0f) +
                   360.0f,
                 360.0f) *
      u::deg;
    const int idx =
      static_cast<int> (std::floor (
        ((deg + 22.5f * u::deg) / (45.0f * u::deg)).numerical_value_in (one))) %
      8;
    return dirs[static_cast<std::size_t> (idx)];
  }

  RadarDishCommand ProgrammingTerminal::dish_command () const noexcept {
    return {
      .spin_multiplier = m_radar_spin,
      .locked_world_bearing = m_track.active ? m_locked_bearing : std::nullopt,
      .pulse_age = m_pulse_age,
    };
  }

  void ProgrammingTerminal::open_view (Tab tab, const TerminalContext& ctx) {
    m_open = true;
    m_tab = tab;
    trigger_pulse ();
    const std::vector<const RadarContact*> list = filtered_contacts (ctx);
    clamp_selection (list);
  }

  void ProgrammingTerminal::close () {
    m_open = false;
  }

  void ProgrammingTerminal::set_tab (Tab tab) {
    m_tab = tab;
  }

  void ProgrammingTerminal::trigger_pulse () {
    m_pulse_age = 0.0f * u::s;
  }

  void ProgrammingTerminal::reset_for_new_world () {
    m_open = false;
    m_track = {};
    m_ops_page = {};
    m_discovered.clear ();
    m_locked_bearing.reset ();
    m_pulse_age = 100.0f * u::s;
    m_selected_contact = 0;
    m_contact_scroll = 0;
  }

  std::vector<const RadarContact*>
  ProgrammingTerminal::filtered_contacts (const TerminalContext& ctx) const {
    const meters_t max_r = radar_range ();
    std::vector<const RadarContact*> out;
    out.reserve (ctx.contacts.size ());
    for (const RadarContact& c : ctx.contacts) {
      if (m_category != RadarCategory::all && c.category != m_category)
        continue;
      if (c.distance > max_r && m_range_index < 3)
        continue;
      out.push_back (&c);
    }
    std::ranges::sort (out, [] (const RadarContact* a, const RadarContact* b) {
      return a->distance < b->distance;
    });
    return out;
  }

  void ProgrammingTerminal::clamp_selection (
    const std::vector<const RadarContact*>& list) {
    if (list.empty ()) {
      m_selected_contact = 0;
      m_contact_scroll = 0;
      return;
    }
    m_selected_contact =
      std::clamp (m_selected_contact, 0, static_cast<int> (list.size ()) - 1);
    if (m_contact_scroll > m_selected_contact)
      m_contact_scroll = m_selected_contact;
  }

  void ProgrammingTerminal::push_shell (std::string line, DisplayColor color) {
    m_shell_lines.push_back ({ std::move (line), color });
    if (m_shell_lines.size () > max_shell_lines)
      m_shell_lines.erase (m_shell_lines.begin ());
  }

  TerminalAction
  ProgrammingTerminal::lock_contact_by_id (const std::string& id,
                                           const TerminalContext& ctx) {
    TerminalAction act;
    for (const RadarContact& c : ctx.contacts) {
      if (c.id == id) {
        m_track.active = true;
        m_track.id = c.id;
        m_track.name = c.name;
        m_track.detail = c.detail;
        m_track.category = c.category;
        m_track.target_position = c.world_position;
        m_track.color = c.color;
        m_locked_bearing = c.bearing;
        trigger_pulse ();
        act.trigger_radar_pulse = true;
        act.set_map_waypoint = plan (c.world_position);
        push_shell (
          "RADAR LOCK -> " + c.name + " (" +
            programming_terminal_parts::format_distance (c.distance) + ", " +
            programming_terminal_parts::format_bearing (c.bearing) + ")",
          programming_terminal_parts::radar_green);
        return act;
      }
    }
    return act;
  }

  TerminalAction ProgrammingTerminal::dispatch (const TerminalContext& ctx) {
    using namespace programming_terminal_parts;
    TerminalAction act;
    const auto it =
      std::ranges::find (ctx.contacts, m_track.id, &RadarContact::id);
    if (!m_track.active || it == ctx.contacts.end ()) {
      push_shell ("Track a live contact before dispatching.", accent_amber);
      return act;
    }
    const auto at = terrain::wrap (plan (it->world_position), ctx.period);
    act.broadcast_message =
      dispatch_pin (at,
                    it->name + " / " + format_distance (it->distance) + " " +
                      format_bearing (it->bearing) + " from station");
    push_shell (*act.broadcast_message, radar_green);
    return act;
  }

  TerminalAction ProgrammingTerminal::clear_lock () {
    TerminalAction act;
    if (m_track.active) {
      m_track.active = false;
      m_locked_bearing.reset ();
      act.clear_map_waypoint = true;
      push_shell ("Radar target lock cleared.",
                  programming_terminal_parts::text_muted);
    }
    return act;
  }

  void ProgrammingTerminal::tick (seconds_t dt, const TerminalContext& ctx) {
    using namespace programming_terminal_parts;
    const seconds_t safe_dt = std::clamp (dt, 0.0f * u::s, 0.12f * u::s);
    m_clock += safe_dt;
    m_pulse_age += safe_dt;
    m_track.found_banner_age += safe_dt;

    // Sweep rotates clockwise at 64 deg/s * spin multiplier.
    const degrees_t step_deg = (64.0f * seconds_value (safe_dt) *
                                m_radar_spin.numerical_value_in (one)) *
                               u::deg;
    m_sweep_deg =
      std::fmod ((m_sweep_deg + step_deg).numerical_value_in (u::deg), 360.0f) *
      u::deg;

    // Live-update tracked radar target position & check if the player reached
    // it!
    if (m_track.active) {
      const auto it =
        std::ranges::find (ctx.contacts, m_track.id, &RadarContact::id);
      if (it != ctx.contacts.end ()) {
        m_track.target_position = it->world_position;
        m_track.name = it->name;
        m_track.color = it->color;
        m_track.detail = it->detail;
        m_locked_bearing = it->bearing;
      } else if (m_track.id.starts_with ("peer:") ||
                 m_track.id.starts_with ("fire:")) {
        m_track.active = false;
        m_locked_bearing.reset ();
        push_shell ("Signal lost: " + m_track.name, accent_amber);
      }
      const plan_displacement_t to_target =
        x_of (ctx.period) > 1.0f * u::m && z_of (ctx.period) > 1.0f * u::m
          ? terrain::torus_offset (plan (ctx.player_position),
                                   plan (m_track.target_position),
                                   ctx.period)
          : plan (m_track.target_position) - plan (ctx.player_position);
      const meters_t dist = length (to_target);
      const meters_t arrival_radius =
        ctx.in_vehicle ? 36.0f * u::m : 22.0f * u::m;
      // Don't instantly mark found while still standing inside the Programming
      // House unless the target itself is genuinely right at the trailhead.
      if (m_track.active && !m_open && dist <= arrival_radius) {
        const bool is_new = m_discovered.insert (m_track.id).second;
        m_track.found_count = static_cast<int> (m_discovered.size ());
        m_track.last_found_name = m_track.name;
        m_track.found_banner_age = 0.0f * u::s;
        m_track.active = false;
        m_locked_bearing.reset ();
        push_shell (
          std::string (is_new ? "DISCOVERY LOGGED: " : "TARGET REACHED: ") +
            m_track.last_found_name +
            " (total: " + std::to_string (m_track.found_count) + ")",
          radar_green);
      }
    }

    // Simulated MoppeOS compile job in the shell tab.
    if (m_building) {
      m_build_timer += safe_dt;
      if (m_build_timer >= 0.45f * u::s) {
        m_build_timer = 0.0f * u::s;
        static constexpr std::array<const char*, 5> steps {
          "[1/5] luv-shaderc -> shaders/world/terrain.lisp  OK",
          "[2/5] Compiling moppe/game/radar_dsp.cc          OK",
          "[3/5] Calibrating 3-dish rooftop phase array     OK",
          "[4/5] Linking moppe-os-kernel.bin (0 warnings)   OK",
          "Build succeeded in 2.2s! All systems nominal.",
        };
        if (m_build_stage < static_cast<int> (steps.size ())) {
          push_shell (steps[static_cast<std::size_t> (m_build_stage)],
                      m_build_stage == 4 ? radar_green : radar_cyan);
          ++m_build_stage;
        }
        if (m_build_stage >= static_cast<int> (steps.size ()))
          m_building = false;
      }
    }

    // Playable Snake game step when open on the Snake tab.
    if (m_open && m_tab == Tab::snake && !m_snake_dead && !m_snake_paused) {
      const seconds_t interval =
        std::max (0.075f,
                  0.145f - 0.003f * static_cast<float> (m_snake_score)) *
        u::s;
      m_snake_accum += safe_dt;
      while (m_snake_accum >= interval && !m_snake_dead) {
        m_snake_accum -= interval;
        step_snake ();
      }
    }
  }

  TerminalAction
  ProgrammingTerminal::execute_shell_command (std::string_view raw,
                                              const TerminalContext& ctx) {
    using namespace programming_terminal_parts;
    TerminalAction act;
    const std::string cmd_full = trim (raw);
    if (cmd_full.empty ())
      return act;

    push_shell ("moppe@house:~$ " + cmd_full, text_bright);
    if (m_shell_history.empty () || m_shell_history.back () != cmd_full)
      m_shell_history.push_back (cmd_full);
    if (m_shell_history.size () > 24)
      m_shell_history.erase (m_shell_history.begin ());
    m_history_cursor = -1;

    std::istringstream iss (cmd_full);
    std::string verb;
    iss >> verb;
    verb = to_lower (verb);
    std::string arg_rest;
    std::getline (iss, arg_rest);
    arg_rest = trim (arg_rest);
    const std::string arg_low = to_lower (arg_rest);

    if (verb == "help" || verb == "?") {
      push_shell ("Commands:", radar_cyan);
      push_shell ("  status           - live world, weather & radar telemetry",
                  text_muted);
      push_shell (
        "  scan [filter]    - sweep radar (e.g. scan plane, scan moose)",
        text_muted);
      push_shell ("  track <name>     - lock rooftop radar & HUD onto target",
                  text_muted);
      push_shell ("  clear-lock       - clear active radar lock", text_muted);
      push_shell ("  time             - show the world clock", text_muted);
      push_shell ("  forecast         - six-hour weather outlook", text_muted);
      push_shell ("  radar-speed <x>  - tune rooftop dish RPM (0.5 .. 4.0)",
                  text_muted);
      push_shell ("  door / alarm     - toggle fire bay door or alarm beacon",
                  text_muted);
      push_shell ("  dispatch         - send the locked position to phones",
                  text_muted);
      push_shell ("  message <text>   - radio the crew or your own phone",
                  text_muted);
      push_shell ("  compile / matrix / snake / games / clear", text_muted);
      return act;
    }

    if (verb == "clear") {
      m_shell_lines.clear ();
      return act;
    }

    if (verb == "status") {
      push_shell ("World seed: " + std::to_string (ctx.world_seed) +
                    "  |  Clock: " + format_clock (ctx.clock),
                  radar_cyan);
      push_shell (
        "Weather: " + std::string (outlook_name (ctx.outlook.front ())) +
          "  |  Wildfires: " + std::to_string (ctx.active_fire_clusters) +
          " clusters (" + std::to_string (ctx.active_wildfires) + " trees)",
        text_muted);
      push_shell ("Radar contacts: " + std::to_string (ctx.contacts.size ()) +
                    "  |  Wildlife: " + std::to_string (ctx.animal_count) +
                    "  |  Mushrooms: " + std::to_string (ctx.mushroom_count),
                  text_muted);
      push_shell ("Targets found: " + std::to_string (discovered_count ()) +
                    "  |  Lock: " +
                    (m_track.active ? m_track.name : std::string ("none")),
                  radar_green);
      return act;
    }

    if (verb == "scan" || verb == "radar" || verb == "find") {
      trigger_pulse ();
      act.trigger_radar_pulse = true;
      std::vector<const RadarContact*> matches;
      for (const RadarContact& c : ctx.contacts) {
        if (arg_low.empty () ||
            to_lower (c.name).find (arg_low) != std::string::npos ||
            to_lower (c.detail).find (arg_low) != std::string::npos ||
            to_lower (category_name (c.category)).find (arg_low) !=
              std::string::npos) {
          matches.push_back (&c);
        }
      }
      std::ranges::sort (matches,
                         [] (const RadarContact* a, const RadarContact* b) {
                           return a->distance < b->distance;
                         });
      if (matches.empty ()) {
        push_shell ("No radar echoes matching '" + arg_rest + "'.",
                    accent_amber);
      } else {
        push_shell (
          "Radar pulse complete — " + std::to_string (matches.size ()) +
            " echoes" +
            (arg_rest.empty () ? "" : " matching '" + arg_rest + "'") + ":",
          radar_cyan);
        const std::size_t shown = std::min<std::size_t> (matches.size (), 6u);
        for (std::size_t i = 0; i < shown; ++i) {
          const RadarContact& c = *matches[i];
          push_shell ("  " + c.name + " — " + format_distance (c.distance) +
                        " " + format_bearing (c.bearing) + " [" + c.detail +
                        "]",
                      c.color);
        }
      }
      return act;
    }

    if (verb == "track" || verb == "lock") {
      if (arg_low.empty ()) {
        push_shell ("Usage: track <name>  (e.g. track plane, track moose)",
                    accent_amber);
        return act;
      }
      const RadarContact* best = nullptr;
      for (const RadarContact& c : ctx.contacts) {
        if (to_lower (c.name).find (arg_low) != std::string::npos ||
            to_lower (c.detail).find (arg_low) != std::string::npos) {
          if (!best || c.distance < best->distance)
            best = &c;
        }
      }
      if (!best) {
        push_shell ("Target '" + arg_rest + "' not found on radar.",
                    accent_coral);
        return act;
      }
      return lock_contact_by_id (best->id, ctx);
    }

    if (verb == "clear-lock" || verb == "unlock")
      return clear_lock ();

    if (verb == "time") {
      if (!arg_rest.empty ())
        push_shell ("The world clock is read-only.", accent_amber);
      push_shell ("World time: " + format_clock (ctx.clock), radar_cyan);
      return act;
    }

    if (verb == "weather" || verb == "forecast") {
      if (!arg_rest.empty ())
        push_shell ("Station weather is read-only.", accent_amber);
      std::string forecast;
      for (std::size_t i = 0; i < ctx.outlook.size (); ++i) {
        if (i)
          forecast += "   /   ";
        forecast += format_clock (ctx.clock +
                                  static_cast<float> (i) * ctx.forecast_step) +
                    " " + outlook_name (ctx.outlook[i]);
      }
      push_shell (forecast, radar_cyan);
      return act;
    }

    if (verb == "radar-speed" || verb == "rpm") {
      try {
        const scale_factor_t mult =
          std::clamp (std::stof (arg_rest), 0.3f, 4.0f) * scale_factor[one];
        m_radar_spin = mult;
        char buf[64];
        std::snprintf (buf,
                       sizeof (buf),
                       "Rooftop radar speed set to %.1fx.",
                       mult.numerical_value_in (one));
        push_shell (buf, radar_green);
      } catch (...) {
        push_shell ("Usage: radar-speed <0.5..4.0>", accent_amber);
      }
      return act;
    }

    if (verb == "door") {
      act.set_garage_door = !ctx.garage_door_open;
      push_shell (ctx.garage_door_open ? "Closing fire station bay door."
                                       : "Opening fire station bay door.",
                  radar_cyan);
      return act;
    }

    if (verb == "alarm") {
      act.set_fire_alarm = !ctx.fire_alarm;
      push_shell (ctx.fire_alarm ? "Fire alarm beacon silenced."
                                 : "Fire alarm beacon ACTIVATED!",
                  ctx.fire_alarm ? text_muted : accent_coral);
      return act;
    }

    if (verb == "dispatch")
      return dispatch (ctx);

    if (verb == "recall") {
      act.recall_bike = true;
      push_shell ("Recalling Trail 90 motorbike to the garage apron.",
                  radar_green);
      return act;
    }

    if (verb == "message" || verb == "say" || verb == "broadcast") {
      if (arg_rest.empty ()) {
        push_shell ("Usage: message <text>", accent_amber);
        return act;
      }
      act.broadcast_message = "OPS: " + arg_rest;
      push_shell ((ctx.companions ? "Crew radio: " : "Your phone: ") + arg_rest,
                  radar_green);
      return act;
    }

    if (verb == "compile" || verb == "build" || verb == "make") {
      m_building = true;
      m_build_timer = 0.35f * u::s;
      m_build_stage = 0;
      push_shell ("Starting MoppeOS incremental build...", radar_cyan);
      return act;
    }

    if (verb == "matrix") {
      m_matrix_rain = !m_matrix_rain;
      push_shell (m_matrix_rain ? "Matrix telemetry overlay ENABLED."
                                : "Matrix telemetry overlay disabled.",
                  radar_green);
      return act;
    }

    if (verb == "games") {
      m_tab = Tab::games;
      return act;
    }
    if (verb == "snake") {
      m_tab = Tab::snake;
      return act;
    }

    push_shell ("Unknown command: '" + verb + "'. Type 'help' for commands.",
                accent_coral);
    return act;
  }

  void ProgrammingTerminal::text_input (const char* utf8) {
    if (!m_open || m_tab != Tab::shell || !utf8)
      return;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*> (utf8);
         *p != 0;
         ++p) {
      if (*p < 0x20 || *p == 0x7f)
        continue;
      if (m_shell_input.size () < max_input_bytes)
        m_shell_input.push_back (static_cast<char> (*p));
    }
  }

  TerminalAction ProgrammingTerminal::handle_key (platform::Key k,
                                                  bool down,
                                                  const TerminalContext& ctx) {
    TerminalAction act;
    if (!m_open || !down)
      return act;

    using Key = platform::Key;
    if (k == Key::Escape) {
      close ();
      act.closed = true;
      return act;
    }

    // Tab switching via 1-5 (outside shell typing, or Tab always cycles tabs).
    if (k == Key::Tab) {
      m_tab = static_cast<Tab> ((static_cast<int> (m_tab) + 1) % 5);
      return act;
    }
    if (m_tab != Tab::shell) {
      if (k == Key::One) {
        m_tab = Tab::radar;
        return act;
      }
      if (k == Key::Two) {
        m_tab = Tab::ops;
        return act;
      }
      if (k == Key::Three) {
        m_tab = Tab::shell;
        return act;
      }
      if (k == Key::Five) {
        m_tab = Tab::games;
        return act;
      }
      if (k == Key::Four) {
        m_tab = Tab::snake;
        return act;
      }
    }

    if (m_tab == Tab::radar) {
      const std::vector<const RadarContact*> list = filtered_contacts (ctx);
      clamp_selection (list);
      if (k == Key::Up || k == Key::W) {
        if (!list.empty ()) {
          m_selected_contact =
            (m_selected_contact + static_cast<int> (list.size ()) - 1) %
            static_cast<int> (list.size ());
          if (m_selected_contact < m_contact_scroll)
            m_contact_scroll = m_selected_contact;
        }
      } else if (k == Key::Down || k == Key::S) {
        if (!list.empty ()) {
          m_selected_contact =
            (m_selected_contact + 1) % static_cast<int> (list.size ());
        }
      } else if (k == Key::Left || k == Key::A) {
        m_category =
          static_cast<RadarCategory> ((static_cast<int> (m_category) + 4) % 5);
        m_selected_contact = 0;
        m_contact_scroll = 0;
      } else if (k == Key::Right || k == Key::D) {
        m_category =
          static_cast<RadarCategory> ((static_cast<int> (m_category) + 1) % 5);
        m_selected_contact = 0;
        m_contact_scroll = 0;
      } else if (k == Key::Enter || k == Key::E) {
        if (!list.empty ())
          return lock_contact_by_id (
            list[static_cast<std::size_t> (m_selected_contact)]->id, ctx);
      } else if (k == Key::Space) {
        trigger_pulse ();
        act.trigger_radar_pulse = true;
      } else if (k == Key::Backspace) {
        return clear_lock ();
      }
      return act;
    }

    if (m_tab == Tab::ops) {
      using namespace programming_terminal_parts;
      if (k == Key::Enter)
        return dispatch (ctx);
      if (k == Key::Backspace)
        return clear_lock ();
      if (k == Key::Up || k == Key::Down) {
        const auto boards = ops_contacts (ctx);
        const std::size_t n = boards[0].size () + boards[1].size ();
        if (!n)
          return act;
        std::size_t index = 0;
        for (const auto& list : boards) {
          const auto it = std::ranges::find_if (list, [&] (const auto* c) {
            return m_track.active && c->id == m_track.id;
          });
          index += it - list.begin ();
          if (it != list.end ())
            break;
        }
        index = k == Key::Up ? (index + n - 1) % n
                             : (index == n ? 0 : (index + 1) % n);
        const std::size_t b = index >= boards[0].size ();
        if (b)
          index -= boards[0].size ();
        m_ops_page[b] = index / board_rows[b];
        return lock_contact_by_id (boards[b][index]->id, ctx);
      }
      return act;
    }

    if (m_tab == Tab::shell) {
      if (k == Key::Backspace) {
        if (!m_shell_input.empty ())
          m_shell_input.pop_back ();
      } else if (k == Key::Enter) {
        const std::string line = m_shell_input;
        m_shell_input.clear ();
        return execute_shell_command (line, ctx);
      } else if (k == Key::Up) {
        if (!m_shell_history.empty ()) {
          if (m_history_cursor < 0)
            m_history_cursor = static_cast<int> (m_shell_history.size ()) - 1;
          else if (m_history_cursor > 0)
            --m_history_cursor;
          m_shell_input =
            m_shell_history[static_cast<std::size_t> (m_history_cursor)];
        }
      } else if (k == Key::Down) {
        if (m_history_cursor >= 0) {
          ++m_history_cursor;
          if (m_history_cursor >= static_cast<int> (m_shell_history.size ())) {
            m_history_cursor = -1;
            m_shell_input.clear ();
          } else {
            m_shell_input =
              m_shell_history[static_cast<std::size_t> (m_history_cursor)];
          }
        }
      }
      return act;
    }

    if (m_tab == Tab::games)
      m_arcade.key (k);

    if (m_tab == Tab::snake) {
      if (k == Key::Space || k == Key::Enter) {
        if (m_snake_dead)
          reset_snake ();
        else
          m_snake_paused = !m_snake_paused;
      } else if (k == Key::R) {
        reset_snake ();
      } else if ((k == Key::Up || k == Key::W) && m_snake_dir.y != 1) {
        m_snake_next_dir = { 0, -1 };
      } else if ((k == Key::Down || k == Key::S) && m_snake_dir.y != -1) {
        m_snake_next_dir = { 0, 1 };
      } else if ((k == Key::Left || k == Key::A) && m_snake_dir.x != 1) {
        m_snake_next_dir = { -1, 0 };
      } else if ((k == Key::Right || k == Key::D) && m_snake_dir.x != -1) {
        m_snake_next_dir = { 1, 0 };
      }
      return act;
    }

    return act;
  }

  void ProgrammingTerminal::handle_pointer_move (points_t x,
                                                 points_t y) noexcept {
    m_pointer_x = x;
    m_pointer_y = y;
  }

  void ProgrammingTerminal::handle_pointer_scroll (
    platform::wheel_travel_t delta) noexcept {
    if (!m_open || m_tab != Tab::radar)
      return;
    if (delta > 0.05f * wheel_travel[one])
      m_contact_scroll = std::max (0, m_contact_scroll - 1);
    else if (delta < -0.05f * wheel_travel[one])
      m_contact_scroll += 1;
  }

  TerminalAction
  ProgrammingTerminal::handle_pointer_button (platform::PointerButton button,
                                              bool down,
                                              points_t x,
                                              points_t y,
                                              points_t width,
                                              points_t height,
                                              const TerminalContext& ctx) {
    using namespace programming_terminal_parts;
    TerminalAction act;
    m_pointer_x = x;
    m_pointer_y = y;
    if (!m_open || !down || button != platform::PointerButton::Primary)
      return act;

    const TerminalLayout l = compute_layout (width, height);
    if (!l.frame.contains (x, y) || l.close_btn.contains (x, y)) {
      close ();
      act.closed = true;
      return act;
    }

    for (int i = 0; i < 5; ++i) {
      if (l.tabs[static_cast<std::size_t> (i)].contains (x, y)) {
        m_tab = static_cast<Tab> (i);
        return act;
      }
    }

    if (m_tab == Tab::radar) {
      for (int i = 0; i < 5; ++i) {
        if (l.cat_btns[static_cast<std::size_t> (i)].contains (x, y)) {
          m_category = static_cast<RadarCategory> (i);
          m_selected_contact = 0;
          m_contact_scroll = 0;
          return act;
        }
      }
      for (int i = 0; i < 4; ++i) {
        if (l.range_btns[static_cast<std::size_t> (i)].contains (x, y)) {
          m_range_index = i;
          m_selected_contact = 0;
          m_contact_scroll = 0;
          return act;
        }
      }
      const std::vector<const RadarContact*> list = filtered_contacts (ctx);
      clamp_selection (list);

      if (l.track_btn.contains (x, y) && !list.empty ())
        return lock_contact_by_id (
          list[static_cast<std::size_t> (m_selected_contact)]->id, ctx);
      if (l.ping_btn.contains (x, y)) {
        trigger_pulse ();
        act.trigger_radar_pulse = true;
        return act;
      }
      if (l.clear_btn.contains (x, y))
        return clear_lock ();

      // Click directly on a radar blip inside the PPI scope!
      const points_t sdx = x - l.scope_cx;
      const points_t sdy = y - l.scope_cy;
      if (hypot (sdx, sdy) <= l.scope_r + 10.0f * u::pt) {
        int best_idx = -1;
        points_t best_d = 18.0f * u::pt;
        for (int i = 0; i < static_cast<int> (list.size ()); ++i) {
          const auto [bx, by] = blip_screen_pos (
            *list[static_cast<std::size_t> (i)], l, radar_range ());
          const points_t bd = hypot (x - bx, y - by);
          if (bd < best_d) {
            best_d = bd;
            best_idx = i;
          }
        }
        if (best_idx >= 0) {
          m_selected_contact = best_idx;
          if (m_selected_contact < m_contact_scroll)
            m_contact_scroll = m_selected_contact;
          else if (m_selected_contact >= m_contact_scroll + l.visible_rows)
            m_contact_scroll = m_selected_contact - l.visible_rows + 1;
          return act;
        }
      }

      // Click a contact row in the list on the right.
      const points_t list_top = l.list_box.y + 26.0f * u::pt;
      if (l.list_box.contains (x, y) && y >= list_top) {
        const int row = static_cast<int> (points_value (y - list_top) /
                                          points_value (l.list_row_h));
        const int idx = m_contact_scroll + row;
        if (idx >= 0 && idx < static_cast<int> (list.size ())) {
          if (idx == m_selected_contact)
            return lock_contact_by_id (list[static_cast<std::size_t> (idx)]->id,
                                       ctx);
          m_selected_contact = idx;
          return act;
        }
      }
      return act;
    }

    if (m_tab == Tab::ops) {
      const auto boards = ops_contacts (ctx);
      for (std::size_t i = 0; i < boards.size (); ++i) {
        const auto& board = l.boards[i];
        const auto& list = boards[i];
        if (list.empty ())
          continue;
        const auto rows = board_rows[i];
        const auto pages = (list.size () + rows - 1) / rows;
        if (board.next.contains (x, y)) {
          m_ops_page[i] = (m_ops_page[i] + 1) % pages;
          return act;
        }
        const auto start = m_ops_page[i] % pages * rows;
        for (std::size_t j = 0; j < rows && start + j < list.size (); ++j)
          if (board.row (j, rows).contains (x, y))
            return lock_contact_by_id (list[start + j]->id, ctx);
      }

      if (l.dispatch_btn.contains (x, y))
        return dispatch (ctx);
      if (l.release_btn.contains (x, y))
        return clear_lock ();
      if (l.status_btn.contains (x, y)) {
        act.broadcast_message =
          "OPS: " + format_clock (ctx.clock) + " / " +
          outlook_name (ctx.outlook.front ()) + " / " +
          std::to_string (ctx.active_fire_clusters) + " fires / " +
          std::to_string (ctx.active_wildfires) + " trees burning";
        return act;
      }

      if (l.dish_btns[0].contains (x, y)) {
        m_radar_spin = 0.5f * scale_factor[one];
        return act;
      }
      if (l.dish_btns[1].contains (x, y)) {
        m_radar_spin = 1.0f * scale_factor[one];
        return act;
      }
      if (l.dish_btns[2].contains (x, y)) {
        m_radar_spin = 2.8f * scale_factor[one];
        return act;
      }
      if (l.dish_btns[3].contains (x, y)) {
        trigger_pulse ();
        act.trigger_radar_pulse = true;
        return act;
      }

      if (l.base_btns[0].contains (x, y)) {
        act.set_garage_door = !ctx.garage_door_open;
        return act;
      }
      if (l.base_btns[1].contains (x, y)) {
        act.set_fire_alarm = !ctx.fire_alarm;
        return act;
      }
      if (l.base_btns[2].contains (x, y)) {
        act.recall_bike = true;
        return act;
      }
      return act;
    }

    if (m_tab == Tab::shell) {
      for (int i = 0; i < 6; ++i) {
        if (l.shell_chips[static_cast<std::size_t> (i)].contains (x, y))
          return execute_shell_command (
            k_shell_chip_cmds[static_cast<std::size_t> (i)], ctx);
      }
      return act;
    }

    if (m_tab == Tab::games)
      m_arcade.click ({ l.body.x, l.body.y, l.body.w, l.body.h }, x, y);

    if (m_tab == Tab::snake) {
      if (l.snake_restart_btn.contains (x, y)) {
        reset_snake ();
        return act;
      }
      if (l.snake_pause_btn.contains (x, y)) {
        if (m_snake_dead)
          reset_snake ();
        else
          m_snake_paused = !m_snake_paused;
        return act;
      }
      return act;
    }

    return act;
  }

  void ProgrammingTerminal::reset_snake () {
    m_snake = { { 9, 7 }, { 8, 7 }, { 7, 7 }, { 6, 7 } };
    m_snake_dir = { 1, 0 };
    m_snake_next_dir = { 1, 0 };
    m_snake_score = 0;
    m_snake_dead = false;
    m_snake_paused = false;
    m_snake_accum = 0.0f * u::s;
    spawn_snake_food ();
  }

  void ProgrammingTerminal::spawn_snake_food () {
    for (int tries = 0; tries < 64; ++tries) {
      m_snake_rng = m_snake_rng * 1664525u + 1013904223u;
      const int fx = static_cast<int> ((m_snake_rng >> 8) % k_snake_cols);
      m_snake_rng = m_snake_rng * 1664525u + 1013904223u;
      const int fy = static_cast<int> ((m_snake_rng >> 8) % k_snake_rows);
      const GridCell cand { fx, fy };
      if (std::ranges::find (m_snake, cand) == m_snake.end ()) {
        m_snake_food = cand;
        return;
      }
    }
    m_snake_food = { 0, 0 };
  }

  void ProgrammingTerminal::step_snake () {
    if (m_snake.empty () || m_snake_dead)
      return;
    m_snake_dir = m_snake_next_dir;
    const GridCell next { m_snake.front ().x + m_snake_dir.x,
                          m_snake.front ().y + m_snake_dir.y };
    if (next.x < 0 || next.x >= k_snake_cols || next.y < 0 ||
        next.y >= k_snake_rows) {
      m_snake_dead = true;
      return;
    }
    const bool eating = (next == m_snake_food);
    const std::size_t check_len =
      eating ? m_snake.size () : m_snake.size () - 1;
    for (std::size_t i = 0; i < check_len; ++i) {
      if (m_snake[i] == next) {
        m_snake_dead = true;
        return;
      }
    }
    m_snake.insert (m_snake.begin (), next);
    if (eating) {
      ++m_snake_score;
      m_snake_high_score = std::max (m_snake_high_score, m_snake_score);
      spawn_snake_food ();
    } else {
      m_snake.pop_back ();
    }
  }

  void ProgrammingTerminal::draw (render::DrawList& dl,
                                  render::TextList& text,
                                  const render::Font* font,
                                  points_t width,
                                  points_t height,
                                  const TerminalContext& ctx) const {
    using namespace programming_terminal_parts;
    if (!m_open)
      return;

    setup_quads (dl);
    // Subtle dark backdrop so the illuminated computer screen pops crisply.
    fill_rect (dl,
               { 0.0f * u::pt, 0.0f * u::pt, width, height },
               DisplayColor (0.01f, 0.02f, 0.03f),
               0.52f * opacity[one]);

    const TerminalLayout l = compute_layout (width, height);
    // Outer monitor bezel & dark glass screen.
    fill_rounded_rect (
      dl, l.frame, 12.0f * u::pt, bezel_bg, 0.98f * opacity[one]);
    stroke_rect (dl, l.frame, bezel_rim, 0.72f * opacity[one], 1.5f * u::pt);
    fill_rounded_rect (
      dl, l.screen, 7.0f * u::pt, screen_bg, 0.98f * opacity[one]);
    fill_rect (dl, l.top_bar, panel_bg, 0.96f * opacity[one]);
    dl.color (radar_cyan.red, radar_cyan.green, radar_cyan.blue, 0.45f);
    dl.line (points_value (l.top_bar.x),
             points_value (l.top_bar.y + l.top_bar.h),
             points_value (l.top_bar.x + l.top_bar.w),
             points_value (l.top_bar.y + l.top_bar.h),
             1.2f);

    // Status LED + title.
    fill_circle (dl,
                 l.top_bar.x + 18.0f * u::pt,
                 l.top_bar.y + 0.5f * l.top_bar.h,
                 4.5f * u::pt,
                 radar_green,
                 op1,
                 14);
    if (font) {
      font->draw (text,
                  points_value (l.top_bar.x + 30.0f * u::pt),
                  points_value (l.top_bar.y + 26.0f * u::pt),
                  "MOPPE-OS // RADAR LAB",
                  make_style (13.0f * u::pt, text_bright, op1));
    }

    // 5 app tabs + Close button.
    static constexpr std::array<const char*, 5> tab_labels {
      "1  RADAR", "2  OPS", "3  TERMINAL", "4  SNAKE", "5  GAMES",
    };
    for (int i = 0; i < 5; ++i) {
      const Rect& r = l.tabs[static_cast<std::size_t> (i)];
      draw_button (dl,
                   text,
                   font,
                   r,
                   r.w < 85.f * u::pt && i == 2
                     ? "3  SHELL"
                     : tab_labels[static_cast<std::size_t> (i)],
                   r.contains (m_pointer_x, m_pointer_y),
                   static_cast<int> (m_tab) == i,
                   radar_cyan);
    }
    draw_button (dl,
                 text,
                 font,
                 l.close_btn,
                 "ESC  X",
                 l.close_btn.contains (m_pointer_x, m_pointer_y),
                 false,
                 accent_coral);

    // =========================================================================
    // TAB 1: LIVE 3-DISH PPI RADAR SCOPE & TARGET FINDER
    // =========================================================================
    if (m_tab == Tab::radar) {
      const std::vector<const RadarContact*> list = filtered_contacts (ctx);
      const int sel = list.empty ()
                        ? -1
                        : std::clamp (m_selected_contact,
                                      0,
                                      static_cast<int> (list.size ()) - 1);

      // Circular dark phosphor radar background.
      fill_circle (dl,
                   l.scope_cx,
                   l.scope_cy,
                   l.scope_r + 6.0f * u::pt,
                   panel_bg,
                   op1,
                   48);
      fill_circle (dl, l.scope_cx, l.scope_cy, l.scope_r, scope_bg, op1, 48);

      // Phosphor trailing sweep wedge (14 fading slices behind sweep arm).
      constexpr int wedge_slices = 14;
      constexpr degrees_t wedge_span = 52.0f * u::deg;
      dl.begin (render::Prim::Triangles);
      for (int s = 0; s < wedge_slices; ++s) {
        const proportion_t f0 =
          (static_cast<float> (s) / wedge_slices) * proportion[one];
        const proportion_t f1 =
          (static_cast<float> (s + 1) / wedge_slices) * proportion[one];
        const radians_t a0 = compass_to_screen_rad (
          m_sweep_deg - wedge_span * f0.numerical_value_in (one));
        const radians_t a1 = compass_to_screen_rad (
          m_sweep_deg - wedge_span * f1.numerical_value_in (one));
        const opacity_t alpha = (0.24f * (1.0f - f0.numerical_value_in (one)) *
                                 (1.0f - f0.numerical_value_in (one))) *
                                opacity[one];
        dl.color (radar_green.red,
                  radar_green.green,
                  radar_green.blue,
                  alpha.numerical_value_in (one));
        dl.vertex (points_value (l.scope_cx), points_value (l.scope_cy));
        dl.vertex (points_value (l.scope_cx + l.scope_r * libm::cos (a0)),
                   points_value (l.scope_cy + l.scope_r * libm::sin (a0)));
        dl.vertex (points_value (l.scope_cx + l.scope_r * libm::cos (a1)),
                   points_value (l.scope_cy + l.scope_r * libm::sin (a1)));
      }
      dl.end ();

      // Concentric range rings & crosshairs.
      for (int ring = 1; ring <= 4; ++ring) {
        const points_t rr = l.scope_r * (static_cast<float> (ring) * 0.25f);
        stroke_circle (dl,
                       l.scope_cx,
                       l.scope_cy,
                       rr,
                       scope_grid,
                       (ring == 4 ? 0.85f : 0.42f) * opacity[one],
                       (ring == 4 ? 1.6f : 1.0f) * u::pt,
                       48);
      }
      dl.color (scope_grid.red, scope_grid.green, scope_grid.blue, 0.36f);
      dl.line (points_value (l.scope_cx - l.scope_r),
               points_value (l.scope_cy),
               points_value (l.scope_cx + l.scope_r),
               points_value (l.scope_cy),
               1.0f);
      dl.line (points_value (l.scope_cx),
               points_value (l.scope_cy - l.scope_r),
               points_value (l.scope_cx),
               points_value (l.scope_cy + l.scope_r),
               1.0f);

      // Expanding pulse ring when PING RADAR is active.
      if (m_pulse_age < 2.2f * u::s) {
        const proportion_t pf =
          (seconds_value (m_pulse_age) / 2.2f) * proportion[one];
        const points_t pr = l.scope_r * pf.numerical_value_in (one);
        stroke_circle (dl,
                       l.scope_cx,
                       l.scope_cy,
                       pr,
                       radar_cyan,
                       (1.0f - pf.numerical_value_in (one)) * 0.90f *
                         opacity[one],
                       2.2f * u::pt,
                       48);
      }

      // Live rotating sweep needle.
      const radians_t sweep_a = compass_to_screen_rad (m_sweep_deg);
      dl.color (radar_green.red, radar_green.green, radar_green.blue, 0.96f);
      dl.line (points_value (l.scope_cx),
               points_value (l.scope_cy),
               points_value (l.scope_cx + l.scope_r * libm::cos (sweep_a)),
               points_value (l.scope_cy + l.scope_r * libm::sin (sweep_a)),
               2.0f);

      // Cardinal letters N / E / S / W cleanly outside the outer scope ring.
      if (font) {
        const render::TextStyle cst =
          make_style (11.5f * u::pt, radar_green, 0.92f * opacity[one]);
        font->draw (text,
                    points_value (l.scope_cx),
                    points_value (l.scope_cy - l.scope_r - 9.0f * u::pt),
                    "N",
                    cst,
                    render::TextAlign::Center);
        font->draw (text,
                    points_value (l.scope_cx),
                    points_value (l.scope_cy + l.scope_r + 17.0f * u::pt),
                    "S",
                    cst,
                    render::TextAlign::Center);
        font->draw (text,
                    points_value (l.scope_cx + l.scope_r + 15.0f * u::pt),
                    points_value (l.scope_cy + 4.0f * u::pt),
                    "E",
                    cst,
                    render::TextAlign::Center);
        font->draw (text,
                    points_value (l.scope_cx - l.scope_r - 15.0f * u::pt),
                    points_value (l.scope_cy + 4.0f * u::pt),
                    "W",
                    cst,
                    render::TextAlign::Center);
      }

      // Draw every filtered radar contact as a glowing phosphor blip!
      for (int i = 0; i < static_cast<int> (list.size ()); ++i) {
        const RadarContact& c = *list[static_cast<std::size_t> (i)];
        const auto [bx, by] = blip_screen_pos (c, l, radar_range ());
        const degrees_t lag = sweep_lag (m_sweep_deg, c.bearing);
        const proportion_t glow =
          std::max (0.35f, 1.0f - lag.numerical_value_in (u::deg) / 210.0f) *
          proportion[one];
        const bool is_sel = (i == sel);
        const bool is_locked = m_track.active && m_track.id == c.id;
        const points_t dot_r =
          (is_locked ? 5.5f : (is_sel ? 4.8f : 3.4f)) * u::pt;

        // Soft halo + bright core.
        fill_circle (dl,
                     bx,
                     by,
                     dot_r * 2.1f,
                     c.color,
                     (0.24f * glow.numerical_value_in (one)) * opacity[one],
                     14);
        fill_circle (
          dl,
          bx,
          by,
          dot_r,
          c.color,
          std::min (1.0f, 0.55f + 0.45f * glow.numerical_value_in (one)) *
            opacity[one],
          14);

        if (is_locked) {
          // Bearing vector from center + pulsing lock ring!
          dl.color (
            radar_green.red, radar_green.green, radar_green.blue, 0.55f);
          dl.line (points_value (l.scope_cx),
                   points_value (l.scope_cy),
                   points_value (bx),
                   points_value (by),
                   1.2f);
          const proportion_t pulse =
            (0.5f + 0.5f * std::sin (seconds_value (m_clock) * 6.0f)) *
            proportion[one];
          stroke_circle (dl,
                         bx,
                         by,
                         (9.0f + 3.0f * pulse.numerical_value_in (one)) * u::pt,
                         radar_green,
                         0.95f * opacity[one],
                         1.8f * u::pt,
                         20);
        } else if (is_sel) {
          stroke_rect (dl,
                       { bx - 7.5f * u::pt,
                         by - 7.5f * u::pt,
                         15.0f * u::pt,
                         15.0f * u::pt },
                       text_bright,
                       0.92f * opacity[one],
                       1.4f * u::pt);
        }
      }

      // Center Programming House home marker.
      fill_circle (
        dl, l.scope_cx, l.scope_cy, 3.5f * u::pt, text_bright, op1, 12);

      // Category filter buttons & Range buttons below the scope.
      static constexpr std::array<const char*, 5> cat_labels {
        "All", "Vehicles", "Wildlife", "Places", "Nature",
      };
      for (int i = 0; i < 5; ++i) {
        const Rect& r = l.cat_btns[static_cast<std::size_t> (i)];
        draw_button (dl,
                     text,
                     font,
                     r,
                     cat_labels[static_cast<std::size_t> (i)],
                     r.contains (m_pointer_x, m_pointer_y),
                     static_cast<int> (m_category) == i,
                     radar_green);
      }
      static constexpr std::array<const char*, 4> range_labels {
        "500 m",
        "1.8 km",
        "4.5 km",
        "Full 10 km",
      };
      for (int i = 0; i < 4; ++i) {
        const Rect& r = l.range_btns[static_cast<std::size_t> (i)];
        draw_button (dl,
                     text,
                     font,
                     r,
                     range_labels[static_cast<std::size_t> (i)],
                     r.contains (m_pointer_x, m_pointer_y),
                     m_range_index == i,
                     radar_cyan);
      }

      // Right-top: Selected Target Telemetry Card.
      fill_rounded_rect (
        dl, l.detail_card, 7.0f * u::pt, panel_bg, 0.96f * opacity[one]);
      stroke_rect (dl, l.detail_card, bezel_rim, 0.55f * opacity[one]);
      if (font) {
        const points_t tx = l.detail_card.x + 12.0f * u::pt;
        if (sel >= 0) {
          const RadarContact& c = *list[static_cast<std::size_t> (sel)];
          const bool is_locked = m_track.active && m_track.id == c.id;
          const bool found = is_discovered (c.id);
          font->draw (text,
                      points_value (tx),
                      points_value (l.detail_card.y + 23.0f * u::pt),
                      c.name + (found ? "  [FOUND]" : ""),
                      make_style (15.5f * u::pt, c.color, op1));
          font->draw (text,
                      points_value (tx),
                      points_value (l.detail_card.y + 44.0f * u::pt),
                      c.detail,
                      make_style (12.0f * u::pt, text_muted, op1));
          font->draw (text,
                      points_value (tx),
                      points_value (l.detail_card.y + 66.0f * u::pt),
                      "DIST: " + format_distance (c.distance) +
                        "   BEARING: " + format_bearing (c.bearing) +
                        "   BAND: " + category_name (c.category),
                      make_style (12.0f * u::pt, text_bright, op1, true));
          font->draw (
            text,
            points_value (tx),
            points_value (l.detail_card.y + 86.0f * u::pt),
            is_locked ? "STATUS: LOCKED — Rooftop dish & HUD waymark tracking!"
                      : "Click TRACK TARGET to aim rooftop dish & guide HUD.",
            make_style (
              11.5f * u::pt, is_locked ? radar_green : text_dim, op1));
        } else {
          font->draw (text,
                      points_value (tx),
                      points_value (l.detail_card.y + 34.0f * u::pt),
                      "No radar echoes in current range & band.",
                      make_style (13.0f * u::pt, text_muted, op1));
          font->draw (text,
                      points_value (tx),
                      points_value (l.detail_card.y + 56.0f * u::pt),
                      "Try widening range to 4.5 km or Full 10 km.",
                      make_style (12.0f * u::pt, text_dim, op1));
        }
      }

      const bool sel_locked =
        sel >= 0 && m_track.active &&
        m_track.id == list[static_cast<std::size_t> (sel)]->id;
      draw_button (dl,
                   text,
                   font,
                   l.track_btn,
                   sel_locked ? "LOCKED" : "TRACK TARGET",
                   l.track_btn.contains (m_pointer_x, m_pointer_y),
                   sel_locked,
                   radar_green);
      draw_button (dl,
                   text,
                   font,
                   l.ping_btn,
                   "PING RADAR",
                   l.ping_btn.contains (m_pointer_x, m_pointer_y),
                   m_pulse_age < 1.2f * u::s,
                   radar_cyan);
      draw_button (dl,
                   text,
                   font,
                   l.clear_btn,
                   "CLEAR LOCK",
                   l.clear_btn.contains (m_pointer_x, m_pointer_y),
                   false,
                   accent_amber);

      // Right-bottom: Scrollable Live Contacts List.
      fill_rounded_rect (
        dl, l.list_box, 7.0f * u::pt, panel_bg, 0.96f * opacity[one]);
      stroke_rect (dl, l.list_box, bezel_rim, 0.48f * opacity[one]);
      if (font) {
        font->draw (text,
                    points_value (l.list_box.x + 10.0f * u::pt),
                    points_value (l.list_box.y + 18.0f * u::pt),
                    "CONTACTS (" + std::to_string (list.size ()) +
                      ")   FOUND: " + std::to_string (discovered_count ()),
                    make_style (11.5f * u::pt, radar_cyan, op1, true));
      }
      const int max_scroll =
        std::max (0, static_cast<int> (list.size ()) - l.visible_rows);
      const int scroll = std::clamp (m_contact_scroll, 0, max_scroll);
      const points_t list_top = l.list_box.y + 26.0f * u::pt;
      for (int row = 0; row < l.visible_rows; ++row) {
        const int idx = scroll + row;
        if (idx >= static_cast<int> (list.size ()))
          break;
        const RadarContact& c = *list[static_cast<std::size_t> (idx)];
        const Rect row_r { l.list_box.x + 6.0f * u::pt,
                           list_top + static_cast<float> (row) * l.list_row_h,
                           l.list_box.w - 12.0f * u::pt,
                           l.list_row_h - 3.0f * u::pt };
        const bool is_sel = (idx == sel);
        const bool is_locked = m_track.active && m_track.id == c.id;
        const bool hov = row_r.contains (m_pointer_x, m_pointer_y);
        if (is_locked || is_sel || hov) {
          fill_rounded_rect (dl,
                             row_r,
                             4.0f * u::pt,
                             is_locked ? btn_active
                                       : (is_sel ? panel_hi : btn_bg),
                             0.92f * opacity[one]);
        }
        fill_circle (dl,
                     row_r.x + 10.0f * u::pt,
                     row_r.y + 0.5f * row_r.h,
                     4.0f * u::pt,
                     c.color,
                     op1,
                     12);
        if (font) {
          const std::string tag = (is_locked ? "* " : "") + c.name +
                                  (is_discovered (c.id) ? " [ok]" : "");
          font->draw (text,
                      points_value (row_r.x + 22.0f * u::pt),
                      points_value (row_r.y + 17.0f * u::pt),
                      tag,
                      make_style (12.0f * u::pt, text_bright, op1));
          font->draw (text,
                      points_value (row_r.x + row_r.w - 8.0f * u::pt),
                      points_value (row_r.y + 17.0f * u::pt),
                      format_distance (c.distance) + " " +
                        cardinal_label (c.bearing),
                      make_style (11.5f * u::pt, text_muted, op1, true),
                      render::TextAlign::Right);
        }
      }
    }

    // =========================================================================
    // TAB 2: OPERATIONS
    // =========================================================================
    else if (m_tab == Tab::ops) {
      using Align = render::TextAlign;
      const auto label = [&] (points_t x,
                              points_t y,
                              std::string_view s,
                              DisplayColor color,
                              points_t size = 13.f * u::pt,
                              Align align = Align::Left) {
        if (font)
          font->draw (text,
                      points_value (x),
                      points_value (y),
                      s,
                      make_style (size, color, op1, true),
                      align);
      };
      const auto panel =
        [&] (const Rect& r, std::string_view title, DisplayColor color) {
          fill_rect (dl, r, panel_bg, op1);
          stroke_rect (dl, r, bezel_rim, .5f * opacity[one]);
          label (r.x + 13.f * u::pt, r.y + 23.f * u::pt, title, color);
        };
      const auto button =
        [&] (const Rect& r, std::string_view s, bool active = false) {
          draw_button (dl,
                       text,
                       font,
                       r,
                       s,
                       r.contains (m_pointer_x, m_pointer_y),
                       active,
                       radar_green);
        };
      const auto boards = ops_contacts (ctx);
      for (std::size_t i = 0; i < boards.size (); ++i) {
        const auto& list = boards[i];
        const auto& b = l.boards[i];
        const auto& p = b.panel;
        panel (p,
               (i ? "FIELD CREW   /   " : "ACTIVE FIRES   /   ") +
                 std::to_string (list.size ()),
               i ? radar_cyan : accent_coral);
        if (list.empty ()) {
          label (p.x + 13.f * u::pt,
                 p.y + 56.f * u::pt,
                 i ? "No companions connected" : "No heat signatures",
                 text_muted);
          continue;
        }
        const auto rows = board_rows[i];
        const auto pages = (list.size () + rows - 1) / rows;
        const auto page = m_ops_page[i] % pages;
        if (pages > 1)
          button (b.next,
                  std::to_string (page + 1) + " / " + std::to_string (pages) +
                    "   >");
        for (std::size_t j = 0; j < rows && page * rows + j < list.size ();
             ++j) {
          const RadarContact& c = *list[page * rows + j];
          const Rect r = b.row (j, rows);
          const bool locked = m_track.active && m_track.id == c.id;
          fill_rect (dl,
                     r,
                     locked                                  ? btn_active
                     : r.contains (m_pointer_x, m_pointer_y) ? btn_hover
                                                             : panel_hi,
                     op1);
          const auto cy = r.y + .5f * r.h;
          const auto tx = r.x + 47.f * u::pt;
          const auto right = r.x + r.w - 10.f * u::pt;
          const auto cx = r.x + 23.f * u::pt;
          stroke_circle (
            dl, cx, cy, 13.f * u::pt, c.color, .65f * opacity[one]);
          const auto angle = compass_to_screen_rad (c.bearing);
          fill_circle (dl, cx, cy, 2.5f * u::pt, c.color, op1);
          fill_circle (dl,
                       cx + 12.f * u::pt * libm::cos (angle),
                       cy + 12.f * u::pt * libm::sin (angle),
                       3.f * u::pt,
                       c.color,
                       op1);
          label (tx, cy - 2.f * u::pt, c.name, text_bright, 14.f * u::pt);
          label (tx,
                 cy + 13.f * u::pt,
                 clip_head_to_width (
                   font,
                   c.detail,
                   make_style (12.f * u::pt, text_muted, op1, true),
                   right - tx - 68.f * u::pt),
                 text_muted,
                 12.f * u::pt);
          label (right,
                 cy - 2.f * u::pt,
                 format_distance (c.distance),
                 locked ? radar_green : text_bright,
                 14.f * u::pt,
                 Align::Right);
          label (right,
                 cy + 13.f * u::pt,
                 format_bearing (c.bearing),
                 text_muted,
                 12.f * u::pt,
                 Align::Right);
        }
      }

      const auto& w = l.outlook;
      panel (w, "WEATHER   /   6 H", radar_cyan);
      label (w.x + w.w - 12.f * u::pt,
             w.y + 23.f * u::pt,
             "Cloud cover  " +
               std::to_string (
                 std::lround (100 * ctx.cloudiness.numerical_value_in (one))) +
               "%",
             text_muted,
             12.f * u::pt,
             Align::Right);
      const auto step = (w.w - 18.f * u::pt) * .25f;
      for (std::size_t i = 0; i < ctx.outlook.size (); ++i) {
        const auto when =
          ctx.clock + static_cast<float> (i) * ctx.forecast_step;
        const auto sky = ctx.outlook[i];
        const auto color = sky == SkyKind::storm     ? accent_coral
                           : sky >= SkyKind::drizzle ? radar_cyan
                           : sky <= SkyKind::fair    ? accent_amber
                                                     : text_muted;
        const Rect slot { w.x + 10.f * u::pt + step * static_cast<float> (i),
                          w.y + 36.f * u::pt,
                          step - 2.f * u::pt,
                          w.h - 47.f * u::pt };
        const auto bg = i ? panel_hi : btn_bg;
        fill_rect (dl, slot, bg, op1);
        fill_rect (dl, { slot.x, slot.y, slot.w, 2.f * u::pt }, color, op1);
        const auto x = slot.x + slot.w * .5f;
        const bool symbol = sky && slot.h >= 84.f * u::pt;
        if (symbol)
          weather_symbol (dl, *sky, when, x, slot.y + slot.h * .5f, bg);
        label (x,
               slot.y + slot.h * (symbol ? .2f : .36f) + 4.f * u::pt,
               format_clock (when),
               i ? text_muted : text_bright,
               14.f * u::pt,
               Align::Center);
        label (x,
               slot.y + slot.h * (symbol ? .81f : .68f) + 4.f * u::pt,
               outlook_name (sky),
               color,
               13.f * u::pt,
               Align::Center);
      }

      const auto& radio = l.radio;
      panel (radio,
             ctx.companions ? "DISPATCH   /   CREW RADIO"
                            : "DISPATCH   /   YOUR PHONE",
             radar_green);
      const auto line = (l.dispatch_btn.y - radio.y - 25.f * u::pt) / 2.f;
      label (radio.x + 12.f * u::pt,
             radio.y + 28.f * u::pt + .5f * line,
             m_track.active ? "Tracking   /   " + m_track.name
                            : "Select a row or use Up / Down to track",
             text_bright);
      const auto style = make_style (12.f * u::pt, text_muted, op1, true);
      label (radio.x + 12.f * u::pt,
             radio.y + 28.f * u::pt + 1.5f * line,
             ctx.last_radio.empty ()
               ? "No messages"
               : clip_head_to_width (
                   font, ctx.last_radio, style, radio.w - 24.f * u::pt),
             text_muted,
             12.f * u::pt);
      button (l.dispatch_btn, "Send pin [Enter]", m_track.active);
      button (l.release_btn, "Clear");
      button (l.status_btn, "Report");

      panel (l.station, "LOCAL   /   RADAR + BAY", radar_cyan);
      label (l.station.x + l.station.w - 12.f * u::pt,
             l.station.y + 23.f * u::pt,
             std::to_string (ctx.contacts.size ()) + " contacts",
             text_muted,
             12.f * u::pt,
             Align::Right);
      button (l.dish_btns[0], "0.5x", m_radar_spin < .75f * scale_factor[one]);
      button (l.dish_btns[1],
              "1.0x",
              m_radar_spin >= .75f * scale_factor[one] &&
                m_radar_spin < 1.8f * scale_factor[one]);
      button (l.dish_btns[2], "2.8x", m_radar_spin >= 1.8f * scale_factor[one]);
      button (l.dish_btns[3], "Pulse", m_pulse_age < 1.5f * u::s);
      button (l.base_btns[0],
              ctx.garage_door_open ? "Close bay" : "Open bay",
              ctx.garage_door_open);
      button (
        l.base_btns[1], ctx.fire_alarm ? "Silence" : "Alarm", ctx.fire_alarm);
      button (l.base_btns[2], "Recall bike");
    }

    // =========================================================================
    // TAB 3: INTERACTIVE MOPPE-OS TERMINAL SHELL
    // =========================================================================
    else if (m_tab == Tab::shell) {
      fill_rounded_rect (dl,
                         l.shell_log,
                         7.0f * u::pt,
                         DisplayColor (0.02f, 0.04f, 0.05f),
                         0.98f * opacity[one]);
      stroke_rect (dl, l.shell_log, bezel_rim, 0.55f * opacity[one]);

      // Optional glowing Matrix telemetry rain backdrop!
      if (m_matrix_rain) {
        const int cols = 28;
        const points_t col_w = l.shell_log.w / static_cast<float> (cols);
        for (int c = 0; c < cols; ++c) {
          const points_t speed =
            (38.0f + static_cast<float> ((c * 37) % 55)) * u::pt;
          const points_t phase =
            std::fmod (seconds_value (m_clock) * points_value (speed) +
                         static_cast<float> (c * 29),
                       points_value (l.shell_log.h)) *
            u::pt;
          for (int tail = 0; tail < 5; ++tail) {
            const points_t py =
              l.shell_log.y + std::fmod (points_value (phase) -
                                           static_cast<float> (tail) * 14.0f +
                                           points_value (l.shell_log.h),
                                         points_value (l.shell_log.h)) *
                                u::pt;
            const Rect cell { l.shell_log.x + static_cast<float> (c) * col_w +
                                4.0f * u::pt,
                              py,
                              4.5f * u::pt,
                              9.0f * u::pt };
            if (cell.y + cell.h < l.shell_log.y + l.shell_log.h)
              fill_rect (dl,
                         cell,
                         radar_green,
                         (0.24f - 0.04f * static_cast<float> (tail)) *
                           opacity[one]);
          }
        }
      }

      if (font) {
        const points_t line_h = 19.0f * u::pt;
        const int max_lines = std::max (
          1,
          static_cast<int> (points_value (l.shell_log.h - 20.0f * u::pt) /
                            points_value (line_h)));
        const int start =
          std::max (0, static_cast<int> (m_shell_lines.size ()) - max_lines);
        for (int i = start; i < static_cast<int> (m_shell_lines.size ()); ++i) {
          const ShellLine& sl = m_shell_lines[static_cast<std::size_t> (i)];
          const points_t ly = l.shell_log.y + 22.0f * u::pt +
                              static_cast<float> (i - start) * line_h;
          font->draw (text,
                      points_value (l.shell_log.x + 12.0f * u::pt),
                      points_value (ly),
                      sl.text,
                      make_style (12.5f * u::pt, sl.color, op1));
        }
      }

      // Clickable quick-command chips.
      for (int i = 0; i < 6; ++i) {
        const Rect& r = l.shell_chips[static_cast<std::size_t> (i)];
        draw_button (dl,
                     text,
                     font,
                     r,
                     k_shell_chip_cmds[static_cast<std::size_t> (i)],
                     r.contains (m_pointer_x, m_pointer_y),
                     false,
                     radar_green);
      }

      // Live typing prompt box.
      fill_rounded_rect (dl, l.shell_prompt, 6.0f * u::pt, panel_bg, op1);
      stroke_rect (
        dl, l.shell_prompt, radar_green, 0.80f * opacity[one], 1.3f * u::pt);
      if (font) {
        const bool blink = std::fmod (seconds_value (m_clock), 0.9f) < 0.5f;
        const std::string prompt_str =
          "moppe@house:~$ " + m_shell_input + (blink ? "_" : " ");
        font->draw (text,
                    points_value (l.shell_prompt.x + 12.0f * u::pt),
                    points_value (l.shell_prompt.y + 22.0f * u::pt),
                    prompt_str,
                    make_style (13.5f * u::pt, radar_green, op1));
      }
    }

    // =========================================================================
    else if (m_tab == Tab::games) {
      m_arcade.draw (dl,
                     text,
                     font,
                     { l.body.x, l.body.y, l.body.w, l.body.h },
                     op1,
                     m_pointer_x,
                     m_pointer_y);
    }

    // TAB 4: PLAYABLE RETRO SNAKE MINI-GAME
    // =========================================================================
    else if (m_tab == Tab::snake) {
      if (font) {
        font->draw (text,
                    points_value (l.body.x + 8.0f * u::pt),
                    points_value (l.body.y + 24.0f * u::pt),
                    "SNAKE.EXE   SCORE: " + std::to_string (m_snake_score) +
                      "   BEST: " + std::to_string (m_snake_high_score),
                    make_style (14.5f * u::pt, radar_green, op1, true));
        font->draw (
          text,
          points_value (l.body.x + 8.0f * u::pt),
          points_value (l.body.y + l.body.h - 4.0f * u::pt),
          "Move: WASD / Arrow Keys   |   Pause / Restart: Space or Enter",
          make_style (11.5f * u::pt, text_muted, op1));
      }
      draw_button (dl,
                   text,
                   font,
                   l.snake_restart_btn,
                   "RESTART",
                   l.snake_restart_btn.contains (m_pointer_x, m_pointer_y),
                   false,
                   radar_cyan);
      draw_button (dl,
                   text,
                   font,
                   l.snake_pause_btn,
                   m_snake_paused ? "RESUME" : "PAUSE",
                   l.snake_pause_btn.contains (m_pointer_x, m_pointer_y),
                   m_snake_paused,
                   accent_amber);

      fill_rounded_rect (dl, l.snake_board, 6.0f * u::pt, scope_bg, op1);
      stroke_rect (
        dl, l.snake_board, radar_green, 0.72f * opacity[one], 1.5f * u::pt);
      const points_t cw = l.snake_board.w / static_cast<float> (k_snake_cols);
      const points_t ch = l.snake_board.h / static_cast<float> (k_snake_rows);

      // Subtle grid lines.
      dl.color (scope_grid.red, scope_grid.green, scope_grid.blue, 0.16f);
      for (int x = 1; x < k_snake_cols; ++x) {
        const points_t gx = l.snake_board.x + static_cast<float> (x) * cw;
        dl.line (points_value (gx),
                 points_value (l.snake_board.y),
                 points_value (gx),
                 points_value (l.snake_board.y + l.snake_board.h),
                 1.0f);
      }
      for (int y = 1; y < k_snake_rows; ++y) {
        const points_t gy = l.snake_board.y + static_cast<float> (y) * ch;
        dl.line (points_value (l.snake_board.x),
                 points_value (gy),
                 points_value (l.snake_board.x + l.snake_board.w),
                 points_value (gy),
                 1.0f);
      }

      // Golden pulsing data-chanterelle food!
      const points_t fcx =
        l.snake_board.x + (static_cast<float> (m_snake_food.x) + 0.5f) * cw;
      const points_t fcy =
        l.snake_board.y + (static_cast<float> (m_snake_food.y) + 0.5f) * ch;
      const proportion_t pulse =
        (0.5f + 0.5f * std::sin (seconds_value (m_clock) * 6.5f)) *
        proportion[one];
      fill_circle (dl,
                   fcx,
                   fcy,
                   cw * (0.46f + 0.12f * pulse.numerical_value_in (one)),
                   accent_amber,
                   0.30f * opacity[one],
                   16);
      fill_circle (dl, fcx, fcy, cw * 0.34f, accent_amber, op1, 16);

      // Glowing emerald snake segments.
      for (std::size_t i = 0; i < m_snake.size (); ++i) {
        const GridCell& seg = m_snake[i];
        const points_t inset = (i == 0 ? 1.5f : 2.5f) * u::pt;
        const Rect sr {
          l.snake_board.x + static_cast<float> (seg.x) * cw + inset,
          l.snake_board.y + static_cast<float> (seg.y) * ch + inset,
          cw - 2.0f * inset,
          ch - 2.0f * inset
        };
        const DisplayColor col =
          i == 0
            ? radar_cyan
            : (i % 2 == 0 ? radar_green : DisplayColor (0.14f, 0.76f, 0.56f));
        fill_rounded_rect (dl, sr, 4.0f * u::pt, col, op1);
      }

      if ((m_snake_dead || m_snake_paused) && font) {
        const Rect banner { l.snake_board.x + 0.22f * l.snake_board.w,
                            l.snake_board.y + 0.38f * l.snake_board.h,
                            0.56f * l.snake_board.w,
                            68.0f * u::pt };
        fill_rounded_rect (
          dl, banner, 8.0f * u::pt, bezel_bg, 0.94f * opacity[one]);
        stroke_rect (dl,
                     banner,
                     m_snake_dead ? accent_coral : accent_amber,
                     op1,
                     1.5f * u::pt);
        font->draw (text,
                    points_value (banner.x + 0.5f * banner.w),
                    points_value (banner.y + 28.0f * u::pt),
                    m_snake_dead ? "GAME OVER" : "PAUSED",
                    make_style (18.0f * u::pt,
                                m_snake_dead ? accent_coral : accent_amber,
                                op1),
                    render::TextAlign::Center);
        font->draw (text,
                    points_value (banner.x + 0.5f * banner.w),
                    points_value (banner.y + 52.0f * u::pt),
                    "Press Space or click RESTART to play again",
                    make_style (12.0f * u::pt, text_muted, op1),
                    render::TextAlign::Center);
      }
    }

    restore_state (dl);
  }

  void
  ProgrammingTerminal::draw_hud_tracker (render::DrawList& dl,
                                         render::TextList& text,
                                         const render::Font* font,
                                         points_t width,
                                         points_t,
                                         const position_t& player,
                                         const plan_extent_t& period) const {
    using namespace programming_terminal_parts;
    if (m_open || !font)
      return;

    const bool show_found = !m_track.last_found_name.empty () &&
                            m_track.found_banner_age < 5.2f * u::s;
    if (!m_track.active && !show_found)
      return;

    setup_quads (dl);
    if (show_found) {
      const opacity_t fade =
        (m_track.found_banner_age > 4.0f * u::s
           ? std::clamp (
               1.0f -
                 seconds_value (m_track.found_banner_age - 4.0f * u::s) / 1.2f,
               0.0f,
               1.0f)
           : 1.0f) *
        opacity[one];
      const points_t bw = 360.0f * u::pt;
      const points_t bh = 44.0f * u::pt;
      const Rect box { 0.5f * (width - bw), 22.0f * u::pt, bw, bh };
      fill_rounded_rect (dl,
                         box,
                         8.0f * u::pt,
                         bezel_bg,
                         (0.90f * fade.numerical_value_in (one)) *
                           opacity[one]);
      stroke_rect (dl,
                   box,
                   radar_green,
                   (0.95f * fade.numerical_value_in (one)) * opacity[one],
                   1.5f * u::pt);
      font->draw (text,
                  points_value (box.x + 0.5f * box.w),
                  points_value (box.y + 18.0f * u::pt),
                  "RADAR TARGET FOUND: " + m_track.last_found_name,
                  make_style (13.0f * u::pt, radar_green, fade),
                  render::TextAlign::Center);
      font->draw (text,
                  points_value (box.x + 0.5f * box.w),
                  points_value (box.y + 35.0f * u::pt),
                  "Logged at Programming House  (Total found: " +
                    std::to_string (m_track.found_count) + ")",
                  make_style (11.0f * u::pt, text_muted, fade),
                  render::TextAlign::Center);
    } else if (m_track.active) {
      const plan_displacement_t off =
        x_of (period) > 1.0f * u::m && z_of (period) > 1.0f * u::m
          ? terrain::torus_offset (
              plan (player), plan (m_track.target_position), period)
          : plan (m_track.target_position) - plan (player);
      const meters_t dist = length (off);
      const degrees_t brg = compass_bearing (off);
      const points_t bw = 390.0f * u::pt;
      const points_t bh = 32.0f * u::pt;
      const Rect box { 0.5f * (width - bw), 16.0f * u::pt, bw, bh };
      fill_rounded_rect (dl, box, 7.0f * u::pt, bezel_bg, 0.84f * opacity[one]);
      stroke_rect (dl, box, m_track.color, 0.72f * opacity[one], 1.2f * u::pt);
      const opacity_t pulse =
        (0.55f + 0.45f * std::sin (seconds_value (m_clock) * 5.0f)) *
        opacity[one];
      fill_circle (dl,
                   box.x + 15.0f * u::pt,
                   box.y + 0.5f * box.h,
                   4.2f * u::pt,
                   m_track.color,
                   pulse,
                   12);
      font->draw (text,
                  points_value (box.x + 27.0f * u::pt),
                  points_value (box.y + 20.5f * u::pt),
                  "RADAR: " + m_track.name,
                  make_style (12.0f * u::pt, text_bright, op1));
      font->draw (text,
                  points_value (box.x + box.w - 10.0f * u::pt),
                  points_value (box.y + 20.5f * u::pt),
                  format_distance (dist) + "  " + format_bearing (brg),
                  make_style (11.5f * u::pt, m_track.color, op1, true),
                  render::TextAlign::Right);
    }
    restore_state (dl);
  }
}
