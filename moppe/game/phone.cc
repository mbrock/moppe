#include <moppe/game/phone.hh>
#include <moppe/utf8.hh>

#include <moppe/game/coins.hh>
#include <moppe/game/machine.hh>
#include <moppe/gfx/signal.hh>
#include <moppe/platform/input.hh>
#include <moppe/render/panels.hh>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <sstream>

#include <nxtai/responses_request.hpp>

namespace moppe::game {
  namespace {
    namespace phone_parts {
      constexpr DisplayColor freja_green (0.20f, 0.76f, 0.48f);
      constexpr DisplayColor self_blue (0.11f, 0.50f, 0.96f);
      constexpr DisplayColor pin_teal (0.09f, 0.58f, 0.54f);
      constexpr DisplayColor bubble_in (0.15f, 0.19f, 0.25f);
      constexpr DisplayColor chassis_dark (0.11f, 0.13f, 0.17f);
      constexpr DisplayColor chassis_rim (0.34f, 0.38f, 0.46f);
      constexpr DisplayColor screen_bg (0.06f, 0.08f, 0.12f);
      constexpr DisplayColor header_bg (0.09f, 0.12f, 0.17f);
      constexpr DisplayColor composer_bg (0.10f, 0.13f, 0.19f);
      constexpr DisplayColor chip_bg (0.14f, 0.19f, 0.27f);
      constexpr DisplayColor chip_hover (0.19f, 0.27f, 0.39f);
      constexpr DisplayColor text_bright (0.96f, 0.97f, 0.99f);
      constexpr DisplayColor text_muted (0.64f, 0.70f, 0.79f);
      constexpr DisplayColor text_dim (0.48f, 0.54f, 0.64f);
      constexpr DisplayColor online_mint (0.28f, 0.90f, 0.54f);

      using Rect = render::ScreenRect;

      std::array<Rect, 3> camera_buttons (points_t width, points_t height) {
        const auto x = width * .5f, y = height - 72.f * u::pt;
        return {
          { { x - 145.f * u::pt, y, 100.f * u::pt, 48.f * u::pt },
            { x - 30.f * u::pt, y - 6.f * u::pt, 60.f * u::pt, 60.f * u::pt },
            { x + 45.f * u::pt, y, 100.f * u::pt, 48.f * u::pt } }
        };
      }

      struct PhoneLayout {
        Rect body;
        Rect screen;
        Rect status_bar;
        Rect header;
        Rect switch_app, goals;
        Arcade::Area games;
        Rect taxi, camera, close_btn;
        Rect city () const {
          return {
            screen.x, screen.y + screen.h - 24.f * u::pt, screen.w, 24.f * u::pt
          };
        }
        Rect stop (std::size_t i) const {
          const auto pitch =
            std::min (47.f * u::pt, (screen.h - 88.f * u::pt) / 8.f);
          return { screen.x + 12.f * u::pt,
                   header.y + header.h + 12.f * u::pt + pitch * float (i),
                   screen.w - 24.f * u::pt,
                   pitch - 6.f * u::pt };
        }
        Rect chat_area;
        std::array<Rect, 3> chips;
        Rect composer;
        Rect pin_btn;
        Rect input_box;
        Rect send_btn;
      };

      PhoneLayout compute_layout (points_t width,
                                  points_t height,
                                  proportion_t slide) noexcept {
        PhoneLayout l;
        const points_t margin_r = 22.0f * u::pt;
        const points_t margin_b = 20.0f * u::pt;
        const points_t body_w =
          std::clamp (width * 0.255f, 286.0f * u::pt, 336.0f * u::pt);
        const points_t body_h =
          std::clamp (height * 0.74f, 410.0f * u::pt, 548.0f * u::pt);
        const proportion_t eased =
          (1.0f - std::pow (1.0f - slide.numerical_value_in (one), 3.0f)) *
          proportion[one];
        const points_t hidden_shift =
          (1.0f - eased.numerical_value_in (one)) * (body_h + 44.0f * u::pt);
        const points_t bx = width - body_w - margin_r;
        const points_t by = height - body_h - margin_b + hidden_shift;

        l.body = { bx, by, body_w, body_h };
        const points_t bezel = 9.0f * u::pt;
        l.screen = {
          bx + bezel, by + bezel, body_w - 2.0f * bezel, body_h - 2.0f * bezel
        };
        l.status_bar = { l.screen.x, l.screen.y, l.screen.w, 28.0f * u::pt };
        l.header = {
          l.screen.x, l.status_bar.y + l.status_bar.h, l.screen.w, 48.0f * u::pt
        };
        l.switch_app = { l.screen.x + l.screen.w * .5f - 74.f * u::pt,
                         l.screen.y + 2.f * u::pt,
                         86.f * u::pt,
                         24.f * u::pt };
        l.goals = { l.switch_app.x + 90.f * u::pt,
                    l.switch_app.y,
                    58.f * u::pt,
                    l.switch_app.h };
        l.games = { l.screen.x + 6.f * u::pt,
                    l.header.y + l.header.h,
                    l.screen.w - 12.f * u::pt,
                    l.screen.h - 84.f * u::pt };
        const points_t close_sz = 26.0f * u::pt;
        l.close_btn = { l.header.x + l.header.w - close_sz - 10.0f * u::pt,
                        l.header.y + 0.5f * (l.header.h - close_sz),
                        close_sz,
                        close_sz };
        l.camera = {
          l.close_btn.x - 66.f * u::pt, l.close_btn.y, 60.f * u::pt, close_sz
        };
        l.taxi = {
          l.camera.x - 49.f * u::pt, l.camera.y, 44.f * u::pt, close_sz
        };

        const points_t home_h = 24.0f * u::pt;
        const points_t comp_h = 42.0f * u::pt;
        const points_t chip_h = 26.0f * u::pt;
        const points_t pad_x = 10.0f * u::pt;
        l.composer = { l.screen.x,
                       l.screen.y + l.screen.h - home_h - comp_h,
                       l.screen.w,
                       comp_h };

        const points_t btn_sz = 30.0f * u::pt;
        const points_t comp_y = l.composer.y + 0.5f * (l.composer.h - btn_sz);
        l.pin_btn = { l.composer.x + pad_x, comp_y, 34.0f * u::pt, btn_sz };
        l.send_btn = {
          l.composer.x + l.composer.w - pad_x - btn_sz, comp_y, btn_sz, btn_sz
        };
        const points_t input_x = l.pin_btn.x + l.pin_btn.w + 6.0f * u::pt;
        const points_t input_w =
          std::max (60.0f * u::pt, l.send_btn.x - 6.0f * u::pt - input_x);
        l.input_box = { input_x, comp_y, input_w, btn_sz };

        const points_t chip_y = l.composer.y - chip_h - 6.0f * u::pt;
        const points_t chip_gap = 6.0f * u::pt;
        const points_t chip_w =
          (l.screen.w - 2.0f * pad_x - 2.0f * chip_gap) / 3.0f;
        for (int i = 0; i < 3; ++i)
          l.chips[static_cast<std::size_t> (i)] = {
            l.screen.x + pad_x + static_cast<float> (i) * (chip_w + chip_gap),
            chip_y,
            chip_w,
            chip_h
          };

        const points_t chat_top = l.header.y + l.header.h + 4.0f * u::pt;
        const points_t chat_bot = chip_y - 6.0f * u::pt;
        l.chat_area = { l.screen.x + 8.0f * u::pt,
                        chat_top,
                        l.screen.w - 16.0f * u::pt,
                        std::max (60.0f * u::pt, chat_bot - chat_top) };
        return l;
      }

      using render::ui::fill_circle;
      using render::ui::fill_rect;
      using render::ui::fill_rounded_rect;
      using render::ui::make_style;

      constexpr DisplayColor medal_gold { 1.f, .77f, .32f };

      void rosette (render::DrawList& dl,
                    points_t cx,
                    points_t cy,
                    points_t radius,
                    opacity_t alpha) {
        for (int i = 0; i < 10; ++i) {
          const radians_t a = i * 36.f * u::deg;
          fill_circle (dl,
                       cx + .71f * radius * cos (a),
                       cy + .71f * radius * sin (a),
                       .30f * radius,
                       medal_gold,
                       alpha);
        }
        fill_circle (dl, cx, cy, radius * .78f, medal_gold, alpha);
        fill_circle (dl, cx, cy, radius * .69f, { .69f, .34f, .08f }, alpha);
        fill_circle (dl, cx, cy, radius * .60f, medal_gold, alpha);
        fill_circle (dl,
                     cx - radius * .15f,
                     cy - radius * .18f,
                     radius * .26f,
                     { 1.f, .92f, .65f },
                     alpha);
      }

      void draw_badges (render::DrawList& dl,
                        render::TextList& text,
                        const render::Font& font,
                        const PhoneLayout& l,
                        const TrailGoals& goals,
                        opacity_t alpha) {
        const auto label = [&] (points_t x,
                                points_t y,
                                std::string_view word,
                                points_t size,
                                DisplayColor color) {
          font.draw (text,
                     points_value (x),
                     points_value (y),
                     word,
                     make_style (size, color, alpha));
        };
        const auto left = l.header.x + 14.f * u::pt;
        label (left,
               l.header.y + 21.f * u::pt,
               "Garage missions",
               17.f * u::pt,
               text_bright);
        label (left,
               l.header.y + 37.f * u::pt,
               std::to_string (goals.total ()) + " of " +
                 std::to_string (TrailGoals::count) +
                 " badges • 4 open all rides",
               12.f * u::pt,
               medal_gold);
        const auto step =
          (l.screen.h - 94.f * u::pt) / static_cast<float> (TrailGoals::count);
        for (int i = 0; i < TrailGoals::count; ++i) {
          const auto mid =
            l.header.y + l.header.h + 6.f * u::pt + (i + .5f) * step;
          const auto& badge = TrailGoals::badges[i];
          const bool done = goals.earned (static_cast<TrailGoals::Goal> (i));
          fill_rounded_rect (dl,
                             { left - 6.f * u::pt,
                               mid - .5f * step + 2.f * u::pt,
                               l.screen.w - 16.f * u::pt,
                               step - 4.f * u::pt },
                             10.f * u::pt,
                             done ? DisplayColor (.09f, .24f, .24f) : header_bg,
                             alpha);
          const auto cx = left + 17.f * u::pt;
          if (done)
            rosette (dl, cx, mid, 14.f * u::pt, alpha);
          else
            render::ui::stroke_circle (
              dl, cx, mid, 11.f * u::pt, text_dim, alpha, 2.f * u::pt);
          label (left + 41.f * u::pt,
                 mid - 1.f * u::pt,
                 badge.name,
                 14.f * u::pt,
                 done ? medal_gold : text_bright);
          label (left + 41.f * u::pt,
                 mid + 14.f * u::pt,
                 badge.task,
                 11.5f * u::pt,
                 done ? text_bright : text_muted);
        }
      }

      void celebrate (render::DrawList& dl,
                      render::TextList& text,
                      const render::Font& font,
                      points_t width,
                      const TrailGoals& goals) {
        const render::ui::Overlay overlay (dl);
        const auto& badge = TrailGoals::badges[*goals.celebration ()];
        const auto age = goals.age ();
        const auto fade = std::min (
          1.f * proportion[one],
          quantity_cast<proportion> (
            std::min (age, TrailGoals::duration - age) / (.32f * u::s)));
        const auto alpha = quantity_cast<opacity> (fade);
        const auto w = std::min (244.f * u::pt, width - 8.f * u::pt);
        const auto x = (width - w) * .5f;
        const auto y = (32.f * fade.numerical_value_in (one) - 12.f) * u::pt;
        const auto cx = x + 34.f * u::pt;
        const auto cy = y + 29.f * u::pt;
        fill_rounded_rect (dl,
                           { x, y, w, 58.f * u::pt },
                           22.f * u::pt,
                           { .045f, .13f, .17f },
                           .96f * alpha);
        rosette (dl, cx, cy, 17.f * u::pt, alpha);
        const auto burst = std::min (1.f, seconds_value (age) / 1.1f);
        for (int i = 0; i < 14; ++i) {
          const radians_t a = (i * 360.f / 14.f + 24.f * burst) * u::deg;
          const auto r = (15.f + (i % 2 ? 31.f : 48.f) * burst) * u::pt;
          fill_circle (dl,
                       cx + r * cos (a),
                       cy + r * sin (a),
                       2.5f * u::pt,
                       i % 2 ? medal_gold : online_mint,
                       (1.f - burst) * alpha);
        }
        font.draw (text,
                   points_value (x + 65.f * u::pt),
                   points_value (y + 22.f * u::pt),
                   "GOAL COMPLETE",
                   make_style (11.f * u::pt, medal_gold, alpha));
        font.draw (text,
                   points_value (x + 65.f * u::pt),
                   points_value (y + 44.f * u::pt),
                   badge.name,
                   make_style (19.f * u::pt, text_bright, alpha));
      }

      std::string format_clock (hours_t clock_hours) {
        if (!std::isfinite (clock_hours.numerical_value_in (u::h)))
          return "00:00";
        const int minutes = static_cast<int> (
          std::floor (clock_hours.numerical_value_in (u::h) * 60.0f));
        const int total_min = ((minutes % 1440) + 1440) % 1440;
        const int hh = total_min / 60;
        const int mm = total_min % 60;
        char buf[16];
        std::snprintf (buf, sizeof buf, "%02d:%02d", hh, mm);
        return buf;
      }

      int rounded_kmh (speed_t speed) {
        if (!std::isfinite (speed.numerical_value_in (u::km / u::h)))
          return 0;
        return std::max (0,
                         static_cast<int> (std::lround (
                           speed.numerical_value_in (u::km / u::h))));
      }

      std::string format_distance_short (meters_t dist) {
        if (!std::isfinite (meters_value (dist)) || dist < 0.0f * u::m)
          dist = 0.0f * u::m;
        char buf[32];
        if (dist >= 999.5f * u::m) {
          std::snprintf (
            buf, sizeof buf, "%.1f km", meters_value (dist) / 1000.0f);
        } else {
          std::snprintf (buf,
                         sizeof buf,
                         "%d m",
                         static_cast<int> (std::lround (meters_value (dist))));
        }
        return buf;
      }

      std::string lowercase (std::string_view s) {
        std::string out;
        out.reserve (s.size ());
        for (unsigned char ch : s)
          out.push_back (static_cast<char> (std::tolower (ch)));
        return out;
      }

      bool has_any (std::string_view haystack,
                    std::initializer_list<std::string_view> needles) {
        for (std::string_view needle : needles)
          if (haystack.find (needle) != std::string_view::npos)
            return true;
        return false;
      }

      std::string trim_copy (std::string_view sv) {
        while (!sv.empty () && (sv.front () == ' ' || sv.front () == '\t' ||
                                sv.front () == '\n' || sv.front () == '\r'))
          sv.remove_prefix (1);
        while (!sv.empty () && (sv.back () == ' ' || sv.back () == '\t' ||
                                sv.back () == '\n' || sv.back () == '\r'))
          sv.remove_suffix (1);
        return std::string (sv);
      }

      std::string describe_activity (const PhoneContext& ctx) {
        if (const std::optional<Machine> m = driven_machine (ctx.doing)) {
          const MachineKind& kind = machine_kind (*m);
          return std::string (kind.name);
        }
        switch (ctx.doing.way) {
        case Doing::Way::glider:
          return "the hang glider";
        case Doing::Way::parachute:
          return "the parachute";
        case Doing::Way::pogo:
          return "the pogo stick";
        case Doing::Way::bus:
          return "the countryside bus";
        case Doing::Way::train:
          return "the train";
        case Doing::Way::market:
          return "the market pickup";
        case Doing::Way::ferry:
          return "the ferry";
        case Doing::Way::passenger:
          return "a friend's ride";
        case Doing::Way::foot:
        default:
          return "on foot";
        }
      }

      // Ordinary readable chat on older clients too. A pin is only an
      // invitation: receiving one never changes the player's route.
      std::optional<plan_position_t> read_dispatch (std::string_view text) {
        if (!text.starts_with ("OPS ["))
          return std::nullopt;
        text.remove_prefix (5);
        const auto coordinate = [&] (int& value, char end) {
          const auto [p, ec] =
            std::from_chars (text.data (), text.data () + text.size (), value);
          if (ec != std::errc {} || p == text.data () + text.size () ||
              *p != end || value < 0 || value > 1000000)
            return false;
          text.remove_prefix (p - text.data () + 1);
          return true;
        };
        int x, z;
        if (!coordinate (x, ',') || !coordinate (z, ']') ||
            !text.starts_with (' ') || text.size () < 2)
          return std::nullopt;
        return plan_position (static_cast<float> (x), static_cast<float> (z));
      }

      std::string grid_reference (plan_position_t at) {
        return "[" + std::to_string (std::lround (meters_value (x_of (at)))) +
               "," + std::to_string (std::lround (meters_value (z_of (at)))) +
               "]";
      }

      // Word-wraps `text` into lines that fit inside `max_w` using the real
      // TrueType font metrics.
      std::vector<std::string> wrap_lines (const render::Font* font,
                                           const std::string& text,
                                           const render::TextStyle& style,
                                           points_t max_w) {
        std::vector<std::string> lines;
        if (text.empty ())
          return lines;
        const auto measure = [&] (std::string_view s) -> points_t {
          if (!font)
            return static_cast<float> (s.size ()) *
                   (0.55f * style.size * u::pt);
          return font->measure (s, style) * u::pt;
        };

        std::size_t pos = 0;
        std::string current;
        while (pos < text.size ()) {
          while (pos < text.size () && text[pos] == ' ')
            ++pos;
          if (pos >= text.size ())
            break;
          std::size_t end = pos;
          while (end < text.size () && text[end] != ' ')
            ++end;
          std::string word = text.substr (pos, end - pos);
          pos = end;

          const std::string trial =
            current.empty () ? word : current + " " + word;
          if (measure (trial) <= max_w) {
            current = trial;
            continue;
          }
          if (!current.empty ()) {
            lines.push_back (current);
            current.clear ();
          }
          // Break single extra-long words cleanly on UTF-8 codepoint
          // boundaries.
          if (measure (word) <= max_w) {
            current = std::move (word);
          } else {
            std::string chunk;
            for (std::size_t i = 0; i < word.size ();) {
              std::size_t step = i;
              utf8::next (word, step);
              const std::string_view cp (word.data () + i, step - i);
              const std::string next = chunk + std::string (cp);
              if (!chunk.empty () && measure (next) > max_w) {
                lines.push_back (chunk);
                chunk.clear ();
              }
              chunk.append (cp);
              i = step;
            }
            current = std::move (chunk);
          }
        }
        if (!current.empty ())
          lines.push_back (current);
        return lines;
      }

    }
  }

  std::string clip_head_to_width (const render::Font* font,
                                  const std::string& text,
                                  const render::TextStyle& style,
                                  points_t max_w) {
    return font ? font->ellipsize (text, style, max_w) : text;
  }

  std::string travel_label (Doing doing) {
    if (const auto m = driven_machine (doing)) {
      std::string name (machine_kind (*m).name);
      if (name.starts_with ("the "))
        name.erase (0, 4);
      if (!name.empty ())
        name[0] = static_cast<char> (
          std::toupper (static_cast<unsigned char> (name[0])));
      return name;
    }
    switch (doing.way) {
    case Doing::Way::glider:
      return "Glider";
    case Doing::Way::parachute:
      return "Parachute";
    case Doing::Way::pogo:
      return "Pogo stick";
    case Doing::Way::bus:
      return "Bus";
    case Doing::Way::train:
      return "Train";
    case Doing::Way::market:
      return "Market pickup";
    case Doing::Way::ferry:
      return "Ferry";
    case Doing::Way::passenger:
      return "Riding along";
    default:
      return "On foot";
    }
  }

  std::string dispatch_pin (plan_position_t at, std::string_view label) {
    return "OPS " + phone_parts::grid_reference (at) + " " +
           std::string (label);
  }

  PhoneSendEvent Phone::respond (const PhoneContext& ctx) {
    const auto target = *m_dispatch;
    m_dispatch.reset ();
    PhoneSendEvent result;
    if (ctx.multiplayer_online || !ctx.peers.empty ()) {
      const auto reply = "En route " + phone_parts::grid_reference (target) +
                         " " + travel_label (ctx.doing);
      result = *send_message (reply, ctx);
    }
    result.accepted_pin = target;
    return result;
  }

  void Phone::reset_for_new_world () {
    m_dispatch.reset ();
    m_goals.reset_visit ();
    m_open = false;
    m_slide = 0.0f * proportion[one];
    m_draft.clear ();
    m_scroll = 0.0f * u::pt;
    m_friend_typing = false;
    m_reply_timer = 0.0f * u::s;
    m_fallback.clear ();
    m_reply = {};
    m_history.clear ();
    m_adventures.clear ();
    m_toast_age = 100.0f * u::s;
  }

  void Phone::set_open (bool open, const PhoneContext& ctx) {
    m_open = open;
    m_trip.reset ();
    m_app = App::chat;
    if (m_open) {
      m_unread = 0;
      m_scroll = 0.0f * u::pt;
      m_toast_age = 100.0f * u::s;
      ensure_greeting (ctx);
    }
  }

  void Phone::ensure_greeting (const PhoneContext& ctx) {
    using namespace phone_parts;
    if (m_greeted || !m_messages.empty ())
      return;
    m_greeted = true;
    if (!ctx.peers.empty ()) {
      const PhonePeerInfo& first = ctx.peers.front ();
      push_message (PhoneMessage {
        .sender = first.name,
        .text = "Connected on the phone! Type a message anytime.",
        .avatar_color = first.jacket,
        .from_self = false,
        .is_location = false,
        .sent_clock = ctx.clock,
      });
      m_unread = 0;
      return;
    }

    std::string greet;
    const std::optional<Machine> m = driven_machine (ctx.doing);
    if (m && *m == Machine::nasa_shuttle) {
      greet = ctx.altitude_agl > 1200.0f * u::m
                ? "Hey! Are you literally in the stratosphere in the Space "
                  "Shuttle right now?! Tell me how the stars look!"
                : "Hey! I see the NASA Space Shuttle sitting on LC-39A! "
                  "Ready to fire the RS-25 engines?";
    } else if (ctx.wildfire_count > 0) {
      if (ctx.wildfire_clusters > 1)
        greet = "Hey! I count " + std::to_string (ctx.wildfire_clusters) +
                " forest fires across the valley. You can find them on "
                "the map and take the fire truck or helicopter.";
      else
        greet = "Hey! I spotted smoke rising in the forest -- grab the fire "
                "truck or helicopter if you want to help put it out!";
    } else if (ctx.rain > 0.25f * proportion[one]) {
      greet = "Rain on the trail again. Did you find a dry spot yet?";
    } else if (ctx.clock < 6.0f * u::h || ctx.clock >= 21.0f * u::h) {
      greet = "Hey night owl! The stars look amazing tonight. Where are you "
              "headed?";
    } else if (!ctx.nearest_place.empty ()) {
      greet = "Hey! How's the view near " + ctx.nearest_place + "?";
    } else {
      greet = "Hey! Glad you brought your phone. Text me anytime, or share a "
              "pin so I can see where you are!";
    }
    push_message (PhoneMessage {
      .sender = "Freja",
      .text = std::move (greet),
      .avatar_color = freja_green,
      .from_self = false,
      .is_location = false,
      .sent_clock = ctx.clock,
    });
    m_unread = 0;
  }

  void Phone::push_message (PhoneMessage msg) {
    m_messages.push_back (std::move (msg));
    if (m_messages.size () > max_messages)
      m_messages.erase (m_messages.begin ());
    m_scroll = 0.0f * u::pt;
  }

  void Phone::remember (std::string event) {
    if (!m_freja)
      return;
    if (m_adventures.size () == 8)
      m_adventures.erase (m_adventures.begin ());
    m_adventures.push_back (std::move (event));
  }

  // Keep the observation with the text it prompted. A later pin may be
  // miles away. Never reconstruct this history from the shared chat UI.
  void Phone::ask_freja (const PhoneContext& ctx, std::string_view text) {
    using namespace phone_parts;
    std::ostringstream note;
    note << "[" << format_clock (ctx.clock) << "; ";
    if (ctx.on_moon)
      note << "Moon, " << travel_label (ctx.doing);
    else {
      note << format_location_pin (ctx) << "; "
           << format_distance_short (ctx.dist_from_home) << " from home; "
           << (ctx.rain > .1f * proportion[one] ? "raining" : "dry")
           << "; forest fires: " << ctx.wildfire_clusters;
      if (!ctx.destination.empty ())
        note << "; heading to " << ctx.destination;
    }
    note << "; mushrooms: " << ctx.basket_mushrooms
         << ", eggs: " << ctx.basket_eggs << ", fish: " << ctx.fish_total;
    if (ctx.camping)
      note << "; camp set up";
    for (const auto& event : m_adventures)
      note << "; earlier: " << event;
    m_adventures.clear ();
    note << "] " << text;
    std::string line;
    utf8::append_line (line, note.str (), 1024);
    m_history.push_back ({ std::move (line), {} });
    if (m_history.size () > 8)
      m_history.erase (m_history.begin ());

    using namespace nxtai::responses;
    openai_responses_request request;
    request.model = "gpt-6.1-terra";
    request.max_output_tokens = 512;
    for (const auto& entry : m_history) {
      request.input_items.push_back (message_item ({ "user", entry.question }));
      if (!entry.answer.empty ())
        request.input_items.push_back (
          message_item ({ "assistant", entry.answer }));
    }
    std::ostringstream instructions;
    instructions << "You're Freja, texting a friend adventuring in the Swedish "
                    "countryside. Answer their latest text in their language, "
                    "in one plain SMS under 150 characters. Be warm and wry. "
                    "No speaker label. The [trail log] describes your friend, "
                    "never you. Use the latest log for current facts and "
                    "earlier texts for names and plans. A campfire pan fries "
                    "what they have: fish first, then eggs, then mushrooms. "
                    "For an outing, pick one open goal. You can only text. "
                    "Don't invent directions, controls, meetings or things "
                    "you've done. Trail goals";
    for (int i = 0; i < TrailGoals::count; ++i) {
      const auto& badge = TrailGoals::badges[i];
      instructions << "; " << badge.name << ": " << badge.task
                   << (m_goals.earned (TrailGoals::Goal (i)) ? " (earned)"
                                                             : " (open)");
    }
    request.instructions = instructions.str ();
    m_reply = m_freja (std::move (request));
    m_deadline = std::chrono::steady_clock::now () + std::chrono::seconds (15);
  }

  std::optional<std::string> Phone::poll_freja () {
    if (!m_reply.valid () || std::chrono::steady_clock::now () >= m_deadline)
      return std::string {};
    if (m_reply.wait_for (std::chrono::seconds (0)) !=
        std::future_status::ready) {
      m_reply_timer = .1f * u::s;
      return std::nullopt;
    }
    std::string reply;
    utf8::append_line (reply, m_reply.get (), 180, true);
    return phone_parts::trim_copy (reply);
  }

  void Phone::schedule_friend_reply (std::string_view player_text,
                                     const PhoneContext& ctx) {
    if (ctx.multiplayer_online || !ctx.peers.empty ()) {
      m_friend_typing = false;
      m_reply = {};
      return;
    }
    m_friend_typing = true;
    const seconds_t jitter =
      static_cast<float> ((m_reply_turn * 37u + player_text.size () * 13u) %
                          5u) *
      0.12f * u::s;
    m_reply_timer = 0.78f * u::s + jitter;
    m_fallback = build_friend_reply (player_text, ctx, m_reply_turn);
    if (m_freja)
      ask_freja (ctx, player_text);
  }

  std::optional<PhoneContext::Stop> Phone::take_arrival () {
    if (!taxi () || !m_trip || m_elapsed < 4.f * u::s)
      return {};
    const auto destination = *m_trip;
    switch_app (App::chat);
    m_open = false;
    return destination;
  }

  void Phone::tick (seconds_t dt, const PhoneContext& ctx) {
    using namespace phone_parts;
    if (!std::isfinite (seconds_value (dt)) || dt <= 0.0f * u::s)
      return;
    m_anim_clock += dt;
    if (taxi () && m_trip)
      m_elapsed += dt;
    m_flash = std::max (seconds_t {}, m_flash - dt);
    if (m_open && m_app == App::games)
      m_arcade.tick (dt);
    m_toast_age = std::min (100.0f * u::s, m_toast_age + dt);

    const proportion_t target = (m_open ? 1.0f : 0.0f) * proportion[one];
    const blend_weight_t ease = smoothing_alpha (12.0f / u::s, dt);
    m_slide =
      (m_slide.numerical_value_in (one) +
       (target.numerical_value_in (one) - m_slide.numerical_value_in (one)) *
         ease.numerical_value_in (one)) *
      proportion[one];
    if (std::fabs (m_slide.numerical_value_in (one) -
                   target.numerical_value_in (one)) < 0.002f)
      m_slide = target;

    if (m_friend_typing) {
      if (ctx.multiplayer_online || !ctx.peers.empty ()) {
        m_friend_typing = false;
        m_reply = {};
        m_fallback.clear ();
        return;
      }
      m_reply_timer -= dt;
      if (m_reply_timer <= 0.0f * u::s) {
        auto answer = poll_freja ();
        if (!answer)
          return;
        m_friend_typing = false;
        m_reply = {};
        const bool offline = answer->empty ();
        std::string reply =
          offline ? std::move (m_fallback) : std::move (*answer);
        ++m_reply_turn;
        if (m_freja) {
          m_history.back ().answer = reply;
          if (offline)
            reply.insert (0, "[Offline] ");
        }
        push_message (PhoneMessage {
          .sender = "Freja",
          .text = reply,
          .avatar_color = freja_green,
          .from_self = false,
          .is_location = false,
          .sent_clock = ctx.clock,
        });
        if (!m_open || m_app != App::chat) {
          ++m_unread;
          m_toast_sender = "Freja";
          m_toast_text = std::move (reply);
          m_toast_color = freja_green;
          m_toast_age = 0.0f * u::s;
        }
      }
    }
  }

  std::optional<PhoneSendEvent> Phone::send_message (std::string_view text,
                                                     const PhoneContext& ctx,
                                                     bool is_location) {
    using namespace phone_parts;
    std::string cleaned = trim_copy (text);
    if (cleaned.empty ())
      return std::nullopt;
    utf8::truncate (cleaned, max_draft_bytes);
    m_greeted = true;
    push_message (PhoneMessage {
      .sender = "You",
      .text = cleaned,
      .avatar_color = ctx.self_jacket,
      .from_self = true,
      .is_location = is_location,
      .sent_clock = ctx.clock,
    });
    schedule_friend_reply (cleaned, ctx);
    const std::uint32_t seq = m_next_seq++;
    if (ctx.multiplayer_online || !ctx.peers.empty ())
      return PhoneSendEvent { .seq = seq, .text = std::move (cleaned) };
    return std::nullopt;
  }

  std::string Phone::format_location_pin (const PhoneContext& ctx) {
    using namespace phone_parts;
    std::string pin = "Pin: ";
    if (ctx.on_moon)
      return pin + "Moon · " + travel_label (ctx.doing);
    if (!ctx.nearest_place.empty ()) {
      pin += "Near " + ctx.nearest_place + " (" +
             format_distance_short (ctx.place_distance) + ")";
    } else {
      pin += format_distance_short (ctx.dist_from_home) + " from home";
    }
    pin += " · " + travel_label (ctx.doing);
    const int kmh = rounded_kmh (ctx.speed);
    if (kmh >= 8)
      pin += ", " + std::to_string (kmh) + " km/h";
    if (ctx.altitude_agl >= 45.0f * u::m)
      pin += ", " + format_distance_short (ctx.altitude_agl) + " up";
    utf8::truncate (pin, max_draft_bytes);
    return pin;
  }

  std::optional<PhoneSendEvent>
  Phone::share_location (const PhoneContext& ctx) {
    return send_message (format_location_pin (ctx), ctx, true);
  }

  void Phone::receive_peer_message (std::string sender,
                                    DisplayColor jacket_color,
                                    std::string text,
                                    hours_t clock) {
    using namespace phone_parts;
    std::string cleaned = trim_copy (text);
    if (cleaned.empty ())
      return;
    utf8::truncate (cleaned, max_draft_bytes);
    std::string who = trim_copy (sender);
    if (who.empty ())
      who = "Friend";
    utf8::truncate (who, 48u);
    const auto dispatch = read_dispatch (cleaned);
    if (dispatch)
      m_dispatch = dispatch;
    const bool is_pin = dispatch || cleaned.starts_with ("Pin: ");
    m_greeted = true;
    push_message (PhoneMessage {
      .sender = who,
      .text = cleaned,
      .avatar_color = jacket_color,
      .from_self = false,
      .is_location = is_pin,
      .sent_clock = clock,
    });
    if (!m_open || m_app != App::chat) {
      ++m_unread;
      m_toast_sender = std::move (who);
      m_toast_text = std::move (cleaned);
      m_toast_color = jacket_color;
      m_toast_age = 0.0f * u::s;
    }
  }

  void Phone::switch_app (App app) {
    m_app = app;
    m_trip.reset ();
    m_selection = 0;
    m_elapsed = {};
    m_selfie = m_shutter = false;
    m_flash = {};
    if (m_app == App::chat) {
      m_unread = 0;
      m_toast_age = 100.f * u::s;
    }
  }

  void Phone::text_input (const char* utf8) {
    using namespace phone_parts;
    if (!m_open || m_app != App::chat || !utf8)
      return;
    utf8::append_line (m_draft, utf8, max_draft_bytes);
  }

  std::optional<PhoneSendEvent>
  Phone::handle_key (platform::Key k, bool down, const PhoneContext& ctx) {
    using namespace phone_parts;
    if (!m_open || !down)
      return std::nullopt;
    if (taxi () || m_app == App::city) {
      const auto count =
        taxi () ? ctx.taxi_stops.size () : std::size_t (CityStyle::count);
      if (k == platform::Key::Escape || k == platform::Key::Tab)
        switch_app (App::chat);
      else if (!m_trip && count) {
        if (k == platform::Key::Up)
          m_selection = (m_selection + count - 1) % count;
        else if (k == platform::Key::Down)
          m_selection = (m_selection + 1) % count;
        else if (k == platform::Key::Enter && m_selection < count) {
          if (taxi ())
            m_trip = ctx.taxi_stops[m_selection];
          else if (ctx.has_city &&
                   (ctx.city_style.owned[m_selection] ||
                    ctx.coins >= CityStyle::prices[m_selection])) {
            PhoneSendEvent action;
            action.decoration = m_selection;
            return action;
          }
        }
      }
      return std::nullopt;
    }
    if (camera ()) {
      if (k == platform::Key::Escape || k == platform::Key::Tab)
        switch_app (App::chat);
      else if (k == platform::Key::Enter)
        m_shutter = true;
      else if (k == platform::Key::Space && ctx.doing == Doing::on_foot ())
        m_selfie = !m_selfie;
      return std::nullopt;
    }
    if (m_app == App::chat && k == platform::Key::Left) {
      switch_app (App::camera);
      return std::nullopt;
    }
    if (k == platform::Key::Tab) {
      if (m_app == App::chat && m_dispatch)
        return respond (ctx);
      switch_app (m_app == App::chat ? App::games : App::chat);
      return std::nullopt;
    }
    if (k == platform::Key::Escape) {
      m_open = false;
      return std::nullopt;
    }
    if (m_app == App::chat && k == platform::Key::Right) {
      switch_app (App::goals);
      return std::nullopt;
    }
    if (m_app == App::goals)
      return std::nullopt;
    if (m_app == App::games) {
      m_arcade.key (k);
      return std::nullopt;
    }
    if (k == platform::Key::Backspace) {
      utf8::pop (m_draft);
      return std::nullopt;
    }
    if (k == platform::Key::Up) {
      m_scroll = std::min (1200.0f * u::pt, m_scroll + 38.0f * u::pt);
      return std::nullopt;
    }
    if (k == platform::Key::Down) {
      m_scroll = std::max (0.0f * u::pt, m_scroll - 38.0f * u::pt);
      return std::nullopt;
    }
    if (k == platform::Key::Enter) {
      const auto command = trim_copy (m_draft);
      if (command == "/taxi" || command == "/city") {
        m_draft.clear ();
        switch_app (command == "/taxi" ? App::taxi : App::city);
        return std::nullopt;
      }
      std::string to_send = std::move (m_draft);
      m_draft.clear ();
      return send_message (to_send, ctx, false);
    }
    return std::nullopt;
  }

  void Phone::handle_pointer_move (points_t x, points_t y) noexcept {
    m_pointer_x = x;
    m_pointer_y = y;
  }

  void Phone::handle_pointer_scroll (platform::wheel_travel_t delta) noexcept {
    if (!m_open || m_app != App::chat ||
        !std::isfinite (delta.numerical_value_in (one)))
      return;
    const points_t step = delta.numerical_value_in (one) * 28.0f * u::pt;
    m_scroll = std::clamp (m_scroll + step, 0.0f * u::pt, 1200.0f * u::pt);
  }

  std::optional<PhoneSendEvent>
  Phone::handle_pointer_button (platform::PointerButton button,
                                bool down,
                                points_t x,
                                points_t y,
                                points_t width,
                                points_t height,
                                const PhoneContext& ctx) {
    using namespace phone_parts;
    m_pointer_x = x;
    m_pointer_y = y;
    if (!m_open || !down || button != platform::PointerButton::Primary)
      return std::nullopt;

    if (camera ()) {
      const auto [back, shutter, flip] = camera_buttons (width, height);
      if (back.contains (x, y))
        return handle_key (platform::Key::Escape, true, ctx);
      if (shutter.contains (x, y))
        return handle_key (platform::Key::Enter, true, ctx);
      if (flip.contains (x, y))
        return handle_key (platform::Key::Space, true, ctx);
      return std::nullopt;
    }
    const PhoneLayout l = compute_layout (width, height, m_slide);
    if (m_app == App::chat && l.city ().contains (x, y)) {
      switch_app (App::city);
      return std::nullopt;
    }
    if (m_app == App::chat && l.taxi.contains (x, y)) {
      switch_app (App::taxi);
      return std::nullopt;
    }
    if (m_app == App::chat && l.camera.contains (x, y)) {
      switch_app (App::camera);
      return std::nullopt;
    }
    if (l.close_btn.contains (x, y) || !l.body.contains (x, y)) {
      m_open = false;
      return std::nullopt;
    }
    if (l.switch_app.contains (x, y)) {
      switch_app (m_app == App::chat ? App::games : App::chat);
      return std::nullopt;
    }
    if (l.goals.contains (x, y)) {
      switch_app (m_app == App::goals ? App::games : App::goals);
      return std::nullopt;
    }
    if (m_app == App::city) {
      for (std::size_t i = 0; i < CityStyle::count; ++i)
        if (l.stop (i).contains (x, y))
          m_selection = i;
      if (l.stop (4).contains (x, y))
        return handle_key (platform::Key::Enter, true, ctx);
      return std::nullopt;
    }
    if (taxi ()) {
      if (m_trip && l.stop (3).contains (x, y))
        switch_app (App::taxi);
      else if (!m_trip)
        for (std::size_t i = 0; i < ctx.taxi_stops.size (); ++i)
          if (l.stop (i).contains (x, y)) {
            m_selection = i;
            return handle_key (platform::Key::Enter, true, ctx);
          }
      return std::nullopt;
    }
    if (m_app == App::goals)
      return std::nullopt;
    if (m_app == App::games) {
      m_arcade.click (l.games, x, y);
      return std::nullopt;
    }
    if (l.pin_btn.contains (x, y))
      return share_location (ctx);
    if (m_dispatch && l.chips[0].contains (x, y))
      return respond (ctx);
    if (l.send_btn.contains (x, y) && !trim_copy (m_draft).empty ())
      return handle_key (platform::Key::Enter, true, ctx);
    const std::array<std::string, 3> replies = quick_replies (ctx);
    for (std::size_t i = 0; i < 3; ++i) {
      if (l.chips[i].contains (x, y))
        return send_message (replies[i], ctx, false);
    }
    return std::nullopt;
  }

  std::array<std::string, 3> Phone::quick_replies (const PhoneContext& ctx) {
    const std::optional<Machine> m = driven_machine (ctx.doing);
    if (!ctx.peers.empty ()) {
      if (m && *m == Machine::nasa_shuttle)
        return { "Launching!", "Look up!", "Meet at pad" };
      return { "Hey!", "Come over!", "Follow me!" };
    }
    if (m && *m == Machine::nasa_shuttle) {
      if (ctx.altitude_agl > 1200.0f * u::m)
        return { "In space!", "See stars?", "Heading down" };
      return { "Launching!", "How high?", "Watch LC-39A" };
    }
    if (ctx.wildfire_count > 0)
      return { "Spot the fire?", "Where am I?", "On my way!" };
    if (m)
      return { "Nice ride!", "Want to race?", "Where am I?" };
    return { "Hey Freja!", "Where am I?", "Let's meet!" };
  }

  std::string Phone::build_friend_reply (std::string_view incoming,
                                         const PhoneContext& ctx,
                                         std::uint32_t turn_index) {
    using namespace phone_parts;
    const std::string low = lowercase (incoming);
    const std::optional<Machine> m = driven_machine (ctx.doing);
    const int kmh = rounded_kmh (ctx.speed);
    const bool in_shuttle = m && *m == Machine::nasa_shuttle;

    if (ctx.on_moon && (incoming.starts_with ("Pin: ") ||
                        has_any (low, { "where", "moon", "lost" })))
      return "You're on the Moon! Can you see Earth from there?";

    if (incoming.starts_with ("Pin: ")) {
      if (in_shuttle && ctx.altitude_agl > 1200.0f * u::m)
        return "Got your pin -- " + format_distance_short (ctx.altitude_agl) +
               " up?! You're practically in low Earth orbit! Open the payload "
               "bay!";
      if (in_shuttle)
        return "Got your pin from LC-39A! Fire up those engines and "
               "punch right through the clouds!";
      if (kmh >= 90)
        return "Whoa, got your pin -- you're flying at " +
               std::to_string (kmh) + " km/h in " + describe_activity (ctx) +
               "! Save some speed for me!";
      if (!ctx.nearest_place.empty ())
        return "Pin received! Looks like you're right near " +
               ctx.nearest_place + ". What's it like there?";
      return "Got your pin! Looks like a gorgeous spot out there.";
    }

    if (has_any (low, { "cook", "fry", "campfire", "egg" })) {
      if (ctx.fish_total > 0)
        return "Fish first! Fry one in the pan over a campfire.";
      if (ctx.basket_eggs > 0)
        return "Eggs for supper! Fry them in the pan over a campfire.";
      if (ctx.basket_mushrooms > 0)
        return "Try frying your mushrooms in the pan over a campfire.";
      return "Bring fish, eggs or mushrooms to fry over a campfire.";
    }

    if (has_any (low,
                 { "space",
                   "nasa",
                   "shuttle",
                   "rocket",
                   "orbit",
                   "stars",
                   "launch",
                   "lc-39",
                   "moon",
                   "stratosphere",
                   "rs-25" })) {
      if (in_shuttle && ctx.altitude_agl > 1200.0f * u::m)
        return "You're already " + format_distance_short (ctx.altitude_agl) +
               " above the island at " + std::to_string (kmh) +
               " km/h! Looking down at the cloud sea from up there is unreal.";
      if (in_shuttle)
        return "Fire all three RS-25 engines and climb through the clouds. "
               "Look for Hubble in the payload bay!";
      return "The NASA Space Shuttle is waiting on Launch Complex 39A over by "
             "the trailhead! Take it up past 3.5 km to see the stars in "
             "broad daylight.";
    }

    if (has_any (low, { "where", "lost", "map", "location", "far", "home" })) {
      std::string spot =
        !ctx.nearest_place.empty ()
          ? "You're about " + format_distance_short (ctx.place_distance) +
              " from " + ctx.nearest_place
          : "You're " + format_distance_short (ctx.dist_from_home) +
              " from home";
      if (ctx.altitude_agl > 35.0f * u::m)
        spot +=
          ", " + format_distance_short (ctx.altitude_agl) + " up in the sky";
      return spot + "! Tap the little map to unfold it.";
    }

    if (has_any (low,
                 { "fire", "smoke", "burn", "wildfire", "rescue", "hose" })) {
      if (ctx.wildfire_count > 0) {
        if (ctx.wildfire_clusters > 1)
          return "There are " + std::to_string (ctx.wildfire_clusters) +
                 " forest fires marked on the map. Grab the fire truck "
                 "cannon, unwind the hose, "
                 "or dip the helicopter bucket in a lake.";
        return "There's still an active forest fire burning! Grab the fire "
               "truck cannon, unwind the hose, or dip the helicopter "
               "bucket in a lake.";
      }
      return "All clear on the fire front right now!";
    }

    if (has_any (low,
                 { "multiplayer",
                   "online",
                   "real friend",
                   "join",
                   "lan",
                   "room",
                   "co-op",
                   "coop" })) {
      return "Want to bring a friend to the same island? Open Multiplayer "
             "on LAN or create a room. Then this phone "
             "chats straight with them!";
    }

    if (has_any (low,
                 { "ride",
                   "bike",
                   "car",
                   "truck",
                   "heli",
                   "plane",
                   "boat",
                   "bus",
                   "race",
                   "fast",
                   "speed",
                   "wheelie" })) {
      if (m) {
        if (kmh >= 80)
          return std::to_string (kmh) + " km/h in " + describe_activity (ctx) +
                 "?! Easy there, champion, you're leaving dust in my eyes!";
        return "Nice choice taking " + describe_activity (ctx) +
               "! Hit the open ridge or the shore road -- I bet you can set a "
               "new speed record.";
      }
      return "You're on foot right now! Try Rides for a motorbike, "
             "rally car or NASA Space Shuttle.";
    }

    if (has_any (
          low,
          { "mushroom", "fish", "eat", "hungry", "camp", "hammock", "pan" })) {
      if (ctx.basket_mushrooms > 0 || ctx.fish_total > 0)
        return "Ooh nice haul -- " + std::to_string (ctx.basket_mushrooms) +
               " mushrooms and " + std::to_string (ctx.fish_total) +
               " fish! Light a campfire and fry them up in the pan!";
      return "Check under the birches for chanterelles and porcini, or cast "
             "from the boat on the lake! Just skip the red fly agarics.";
    }

    if (has_any (low,
                 { "weather",
                   "rain",
                   "cloud",
                   "sun",
                   "storm",
                   "snow",
                   "cold",
                   "night",
                   "time" })) {
      const std::string t = format_clock (ctx.clock);
      if (ctx.rain > 0.25f * proportion[one])
        return "It's " + t +
               " and pouring out there! Cozy weather for a campfire or "
               "climbing above the cloud deck.";
      if (ctx.clock < 6.0f * u::h || ctx.clock >= 20.5f * u::h)
        return "It's " + t +
               " -- crisp starry night across the fjords. Perfect for "
               "spotlights or stargazing!";
      return "It's " + t +
             " with gorgeous mountain light over the valley. Hard to beat a "
             "day like this!";
    }

    if (has_any (low,
                 { "who are you",
                   "your name",
                   "how are you",
                   "what are you doing" })) {
      return "I'm Freja, your trail buddy! Right now I'm watching the ridges "
             "and checking my radio -- how's the adventure going on your end?";
    }

    if (has_any (low, { "joke", "funny" })) {
      static constexpr const char* jokes[] = {
        "Why did the Space Shuttle stay out past bedtime? It needed a little "
        "more space!",
        "What's a Swedish moose's favourite music? Heavy antler-metal!",
        "Why don't chanterelles ever get lost? They always stick to the "
        "birch trails!",
      };
      return jokes[turn_index % std::size (jokes)];
    }

    if (has_any (low, { "bye", "see ya", "later", "goodnight", "gtg" })) {
      return "Catch you on the trail! Write again anytime.";
    }

    if (has_any (low, { "thank", "thx", "cheers" })) {
      return "Anytime! That's what trail buddies are for.";
    }

    if (has_any (low, { "hi", "hey", "hello", "yo", "hej", "sup", "hola" })) {
      if (in_shuttle)
        return "Hey astronaut! Love seeing you in the NASA Space Shuttle. "
               "Ready to punch through the clouds?";
      if (m)
        return "Hey! Having fun out there in " + describe_activity (ctx) +
               "? Tap Pin anytime to show me where you are!";
      return "Hey! Good to hear from you! Where are we exploring today?";
    }

    if (has_any (low, { "meet", "come", "hang out", "follow", "here" }))
      return "I'm only here by phone. Send a pin and I'll keep you company!";

    if (has_any (low,
                 { "haha", "lol", "lmao", "cool", "awesome", "wow", "nice" })) {
      static constexpr const char* cheers[] = {
        "Right?! This island is full of surprises.",
        "Haha, totally! Send me a Pin if you find a wild view.",
        "Love that energy! Wait till you see the view from above the clouds.",
      };
      return cheers[turn_index % std::size (cheers)];
    }

    // Varied context-aware conversational fallbacks so chatting always feels
    // alive and grounded in what the player is actually doing.
    if (in_shuttle && ctx.altitude_agl > 1000.0f * u::m) {
      return "Copy that from mission control! You're cruising at " +
             format_distance_short (ctx.altitude_agl) +
             " -- the blue horizon curve must look incredible!";
    }
    if (m && kmh > 60) {
      return "Whoa, texting at " + std::to_string (kmh) + " km/h in " +
             describe_activity (ctx) + "?! Keep one eye on those birch trees!";
    }
    static constexpr const char* banter[] = {
      "Ooh tell me more! What can you see from where you are?",
      "Sounds like an awesome adventure! Have you tried flying the NASA "
      "Space Shuttle from LC-39A yet?",
      "Nice! If you spot a good mountain overlook or a herd of reindeer, "
      "drop me a Pin!",
      "Totally with you! The valley mist looks magic out there today.",
    };
    return banter[turn_index % std::size (banter)];
  }

  void Phone::draw (render::DrawList& dl,
                    render::TextList& text,
                    const render::Font* font,
                    points_t width,
                    points_t height,
                    const PhoneContext& ctx) const {
    using namespace phone_parts;
    const bool touch = platform::touch_controls ();
    if (!std::isfinite (points_value (width)) ||
        !std::isfinite (points_value (height)) || width <= 0.0f * u::pt ||
        height <= 0.0f * u::pt)
      return;

    if (camera ()) {
      const auto [back, shutter, flip] = camera_buttons (width, height);
      const auto solid = 1.f * opacity[one];
      const auto button = [&] (Rect rect, const char* label) {
        fill_rounded_rect (dl, rect, 24.f * u::pt, screen_bg, .85f * solid);
        if (font)
          font->draw (text,
                      points_value (rect.x + rect.w * .5f),
                      points_value (rect.y + 29.f * u::pt),
                      label,
                      make_style (13.f * u::pt, text_bright, solid),
                      render::TextAlign::Center);
      };
      button (back, touch ? "Back" : "Back [Esc]");
      if (ctx.doing == Doing::on_foot ())
        button (flip,
                selfie () ? (touch ? "Rear" : "Rear [Space]")
                          : (touch ? "Selfie" : "Selfie [Space]"));
      const auto x = width * .5f, y = shutter.y + shutter.h * .5f;
      fill_circle (dl, x, y, 30.f * u::pt, text_bright, solid);
      fill_circle (dl, x, y, 27.f * u::pt, screen_bg, solid);
      fill_circle (dl,
                   x,
                   y,
                   24.f * u::pt,
                   m_flash > seconds_t {} ? online_mint : text_bright,
                   solid);
      if (font && !touch)
        font->draw (text,
                    points_value (x),
                    points_value (y + 4.f * u::pt),
                    "Enter",
                    make_style (12.f * u::pt, screen_bg, solid),
                    render::TextAlign::Center);
      return;
    }
    if (!visible () && font && m_goals.celebration ())
      celebrate (dl, text, *font, width, m_goals);
    // 1. Incoming-message toast banner when the phone is tucked away.
    if (!m_open && m_slide < 0.08f * proportion[one] &&
        m_toast_age < 6.0f * u::s && !m_toast_text.empty ()) {
      const proportion_t enter =
        std::clamp (seconds_value (m_toast_age) / 0.25f, 0.0f, 1.0f) *
        proportion[one];
      const proportion_t leave =
        std::clamp ((6.0f - seconds_value (m_toast_age)) / 0.45f, 0.0f, 1.0f) *
        proportion[one];
      const opacity_t alpha = std::min (enter.numerical_value_in (one),
                                        leave.numerical_value_in (one)) *
                              opacity[one];
      if (alpha > 0.01f * opacity[one]) {
        const points_t tw = std::max (
          120.0f * u::pt, std::min (356.0f * u::pt, width - 36.0f * u::pt));
        const points_t th = 60.0f * u::pt;
        const points_t tx = width - tw - 20.0f * u::pt;
        const points_t slide_y =
          (1.0f - enter.numerical_value_in (one)) * (-24.0f * u::pt);
        const points_t ty = 18.0f * u::pt + slide_y;
        const Rect card { tx, ty, tw, th };

        const render::ui::Overlay overlay (dl);
        fill_rounded_rect (dl,
                           { tx + 2.0f * u::pt, ty + 4.0f * u::pt, tw, th },
                           16.0f * u::pt,
                           DisplayColor (0.0f, 0.0f, 0.0f),
                           0.40f * alpha);
        fill_rounded_rect (dl,
                           card,
                           16.0f * u::pt,
                           DisplayColor (0.09f, 0.12f, 0.18f),
                           0.94f * alpha);
        fill_circle (dl,
                     tx + 24.0f * u::pt,
                     ty + 30.0f * u::pt,
                     13.0f * u::pt,
                     m_toast_color,
                     alpha);

        if (font) {
          const render::TextStyle init_st =
            make_style (12.0f * u::pt, text_bright, alpha);
          const std::string_view init = utf8::first (m_toast_sender, "F");
          font->draw (text,
                      points_value (tx + 24.0f * u::pt),
                      points_value (ty + 34.0f * u::pt),
                      init,
                      init_st,
                      render::TextAlign::Center);
          const render::TextStyle who_st =
            make_style (12.5f * u::pt, text_bright, alpha);
          font->draw (text,
                      points_value (tx + 46.0f * u::pt),
                      points_value (ty + 24.0f * u::pt),
                      m_toast_sender,
                      who_st,
                      render::TextAlign::Left);
          const render::TextStyle hint_st =
            make_style (10.5f * u::pt, online_mint, 0.92f * alpha);
          font->draw (text,
                      points_value (tx + tw - 12.0f * u::pt),
                      points_value (ty + 24.0f * u::pt),
                      touch ? "New message" : "C to reply",
                      hint_st,
                      render::TextAlign::Right);
          const render::TextStyle msg_st =
            make_style (11.5f * u::pt, text_muted, alpha);
          const std::string preview =
            clip_head_to_width (font, m_toast_text, msg_st, tw - 60.0f * u::pt);
          font->draw (text,
                      points_value (tx + 46.0f * u::pt),
                      points_value (ty + 43.0f * u::pt),
                      preview,
                      msg_st,
                      render::TextAlign::Left);
        }
      }
      return;
    }

    if (!visible ())
      return;

    const opacity_t alpha =
      std::clamp (m_slide.numerical_value_in (one) * 1.15f, 0.0f, 1.0f) *
      opacity[one];
    const PhoneLayout l = compute_layout (width, height, m_slide);

    const render::ui::Overlay overlay (dl);

    // Drop shadow behind the smartphone handset.
    fill_rounded_rect (dl,
                       { l.body.x + 5.0f * u::pt,
                         l.body.y + 10.0f * u::pt,
                         l.body.w + 2.0f * u::pt,
                         l.body.h + 2.0f * u::pt },
                       32.0f * u::pt,
                       DisplayColor (0.0f, 0.0f, 0.0f),
                       0.46f * alpha);

    // Side hardware buttons (left volume rocker, right power key).
    fill_rounded_rect (dl,
                       { l.body.x - 2.5f * u::pt,
                         l.body.y + 84.0f * u::pt,
                         3.0f * u::pt,
                         28.0f * u::pt },
                       1.5f * u::pt,
                       chassis_rim,
                       alpha);
    fill_rounded_rect (dl,
                       { l.body.x - 2.5f * u::pt,
                         l.body.y + 120.0f * u::pt,
                         3.0f * u::pt,
                         28.0f * u::pt },
                       1.5f * u::pt,
                       chassis_rim,
                       alpha);
    fill_rounded_rect (dl,
                       { l.body.x + l.body.w - 0.5f * u::pt,
                         l.body.y + 106.0f * u::pt,
                         3.0f * u::pt,
                         42.0f * u::pt },
                       1.5f * u::pt,
                       chassis_rim,
                       alpha);

    // Metallic rim and dark titanium outer bezel.
    fill_rounded_rect (dl,
                       { l.body.x - 1.2f * u::pt,
                         l.body.y - 1.2f * u::pt,
                         l.body.w + 2.4f * u::pt,
                         l.body.h + 2.4f * u::pt },
                       31.0f * u::pt,
                       chassis_rim,
                       0.90f * alpha);
    fill_rounded_rect (dl, l.body, 30.0f * u::pt, chassis_dark, 0.99f * alpha);

    // Midnight OLED display glass.
    fill_rounded_rect (dl, l.screen, 23.0f * u::pt, screen_bg, 0.96f * alpha);

    // Top header band (below status bar).
    fill_rect (dl, l.header, header_bg, 0.96f * alpha);
    fill_rect (dl,
               { l.header.x,
                 l.header.y + l.header.h - 1.0f * u::pt,
                 l.header.w,
                 1.0f * u::pt },
               DisplayColor (0.20f, 0.25f, 0.34f),
               0.75f * alpha);

    fill_rounded_rect (dl, l.switch_app, 12.f * u::pt, pin_teal, alpha);
    if (font)
      font->draw (text,
                  points_value (l.switch_app.x + l.switch_app.w * .5f),
                  points_value (l.screen.y + 18.f * u::pt),
                  m_app != App::chat
                    ? (m_unread ? "Chat •" : "Chat")
                    : (touch || m_dispatch ? "Games" : "Games [Tab]"),
                  make_style (12.f * u::pt, text_bright, alpha),
                  render::TextAlign::Center);

    fill_rounded_rect (dl, l.goals, 12.f * u::pt, medal_gold, alpha);
    if (font)
      font->draw (text,
                  points_value (l.goals.x + .5f * l.goals.w),
                  points_value (l.screen.y + 18.f * u::pt),
                  m_app == App::goals ? "Games" : "Goals",
                  make_style (12.f * u::pt, screen_bg, alpha),
                  render::TextAlign::Center);

    // Signal bars & battery icon in the top-right status bar.
    const points_t sig_x = l.screen.x + l.screen.w - 54.0f * u::pt;
    const points_t sig_base = l.screen.y + 18.0f * u::pt;
    for (int bar = 0; bar < 4; ++bar) {
      const points_t bh = (4.0f + static_cast<float> (bar) * 2.2f) * u::pt;
      fill_rect (dl,
                 { sig_x + static_cast<float> (bar) * 4.2f * u::pt,
                   sig_base - bh,
                   2.6f * u::pt,
                   bh },
                 text_bright,
                 0.90f * alpha);
    }
    const Rect batt { l.screen.x + l.screen.w - 32.0f * u::pt,
                      l.screen.y + 9.0f * u::pt,
                      18.0f * u::pt,
                      9.0f * u::pt };
    fill_rounded_rect (dl,
                       batt,
                       2.5f * u::pt,
                       DisplayColor (0.40f, 0.45f, 0.54f),
                       0.90f * alpha);
    fill_rounded_rect (dl,
                       { batt.x + 1.5f * u::pt,
                         batt.y + 1.5f * u::pt,
                         13.5f * u::pt,
                         6.0f * u::pt },
                       1.5f * u::pt,
                       online_mint,
                       0.95f * alpha);
    fill_rect (
      dl,
      { batt.x + batt.w, batt.y + 2.5f * u::pt, 2.0f * u::pt, 4.0f * u::pt },
      DisplayColor (0.50f, 0.55f, 0.64f),
      0.90f * alpha);

    // Close 'x' button.
    const bool close_hov = l.close_btn.contains (m_pointer_x, m_pointer_y);
    fill_circle (dl,
                 l.close_btn.x + 0.5f * l.close_btn.w,
                 l.close_btn.y + 0.5f * l.close_btn.h,
                 0.5f * l.close_btn.w,
                 close_hov ? DisplayColor (0.28f, 0.34f, 0.44f)
                           : DisplayColor (0.17f, 0.21f, 0.29f),
                 alpha);

    if (font) {
      // Status bar time.
      const render::TextStyle clock_st =
        make_style (11.0f * u::pt, text_bright, 0.95f * alpha, true);
      font->draw (text,
                  points_value (l.screen.x + 16.0f * u::pt),
                  points_value (l.screen.y + 18.0f * u::pt),
                  format_clock (ctx.clock),
                  clock_st,
                  render::TextAlign::Left);
      const render::TextStyle close_st =
        make_style (13.0f * u::pt, text_bright, 0.90f * alpha);
      font->draw (
        text,
        points_value (l.close_btn.x + 0.5f * l.close_btn.w),
        points_value (l.close_btn.y + 0.5f * l.close_btn.h + 4.5f * u::pt),
        "x",
        close_st,
        render::TextAlign::Center);
    }
    if (m_app == App::taxi || m_app == App::city) {
      if (!font)
        return;
      const auto label =
        [&] (const Rect& rect, std::string_view title, DisplayColor colour) {
          font->draw (text,
                      points_value (rect.x + 14.f * u::pt),
                      points_value (rect.y + 25.f * u::pt),
                      title,
                      make_style (15.f * u::pt, colour, alpha));
        };
      if (m_app == App::city) {
        label (l.header, "My city   /   " + balance (ctx.coins), medal_gold);
        if (!ctx.has_city) {
          label (l.stop (0), "No city in this world", text_muted);
          return;
        }
        const auto& style = ctx.city_style;
        for (std::size_t i = 0; i < CityStyle::count; ++i) {
          const bool selected = i == m_selection;
          fill_rounded_rect (dl,
                             l.stop (i),
                             10.f * u::pt,
                             selected ? medal_gold : chip_bg,
                             alpha);
          const auto price = style.owned[i] ? (style.active[i] ? "On" : "Off")
                                            : balance (CityStyle::prices[i]);
          label (l.stop (i),
                 std::string (CityStyle::names[i]) + "   /   " + price,
                 selected ? screen_bg : text_bright);
        }
        const bool owned = style.owned[m_selection];
        const bool afford =
          owned || ctx.coins >= CityStyle::prices[m_selection];
        label (l.stop (3),
               owned ? "Yours to switch for free" : "Preview   /   No charge",
               text_muted);
        fill_rounded_rect (
          dl, l.stop (4), 10.f * u::pt, afford ? pin_teal : chip_bg, alpha);
        label (l.stop (4),
               !afford                     ? "Earn coins at the market"
               : !owned                    ? "Buy and apply"
               : style.active[m_selection] ? "Turn off"
                                           : "Turn on",
               text_bright);
        label (l.stop (5),
               touch ? "100 coins = $1" : "Enter to apply   ·   100 coins = $1",
               text_muted);
        return;
      }
      label (l.header, "Taxi   /   Fast travel", medal_gold);
      if (m_trip) {
        label (l.stop (0), m_trip->name, text_bright);
        label (l.stop (1),
               m_elapsed < 1.f * u::s ? "Cab on its way…" : "On the road…",
               text_muted);
        const auto lane = l.stop (2);
        const auto t =
          std::clamp ((seconds_value (m_elapsed) - 1.f) / 3.f, 0.f, 1.f);
        const auto x =
          lane.x + (lane.w - 38.f * u::pt) * smoothstep (0.f, 1.f, t);
        const auto y = lane.y + 18.f * u::pt;
        fill_rect (dl, { lane.x, y, lane.w, 3.f * u::pt }, chip_hover, alpha);
        fill_rect (
          dl, { lane.x, y, x - lane.x, 3.f * u::pt }, medal_gold, alpha);
        const auto cab = [&] (points_t dx,
                              points_t dy,
                              points_t w,
                              points_t h,
                              DisplayColor colour) {
          fill_rounded_rect (
            dl, { x + dx, y + dy, w, h }, 3.f * u::pt, colour, alpha);
        };
        cab (
          0.f * u::pt, -10.f * u::pt, 38.f * u::pt, 11.f * u::pt, medal_gold);
        cab (
          7.f * u::pt, -17.f * u::pt, 22.f * u::pt, 10.f * u::pt, medal_gold);
        cab (10.f * u::pt, -15.f * u::pt, 16.f * u::pt, 5.f * u::pt, screen_bg);
        cab (5.f * u::pt, -4.f * u::pt, 8.f * u::pt, 8.f * u::pt, text_bright);
        cab (25.f * u::pt, -4.f * u::pt, 8.f * u::pt, 8.f * u::pt, text_bright);
        fill_rounded_rect (dl, l.stop (3), 10.f * u::pt, chip_bg, alpha);
        label (l.stop (3), "Cancel ride", text_bright);
      } else if (ctx.taxi_stops.empty ()) {
        label (l.stop (0), "No pickup available here", text_muted);
      } else {
        for (std::size_t i = 0; i < ctx.taxi_stops.size (); ++i) {
          const auto row = l.stop (i);
          const bool active =
            i == m_selection || row.contains (m_pointer_x, m_pointer_y);
          fill_rounded_rect (
            dl, row, 10.f * u::pt, active ? medal_gold : chip_bg, alpha);
          label (row, ctx.taxi_stops[i].name, active ? screen_bg : text_bright);
        }
        label (l.stop (ctx.taxi_stops.size ()),
               touch ? "Tap a stop to call a cab"
                     : "Up / Down   ·   Enter to call",
               text_muted);
      }
      return;
    }
    if (m_app == App::goals) {
      if (font)
        draw_badges (dl, text, *font, l, m_goals, alpha);
      return;
    }
    if (m_app == App::games) {
      if (font) {
        font->draw (text,
                    points_value (l.header.x + 12.f * u::pt),
                    points_value (l.header.y + 20.f * u::pt),
                    m_dispatch ? "Games   /   Pin in chat" : "Games",
                    make_style (15.f * u::pt, online_mint, alpha));
        font->draw (text,
                    points_value (l.header.x + 12.f * u::pt),
                    points_value (l.header.y + 36.f * u::pt),
                    touch ? "Tap a game to play"
                          : "Q/E switch   Arrows move   Enter play",
                    make_style (11.f * u::pt, text_muted, alpha));
      }
      m_arcade.draw (dl, text, font, l.games, alpha, m_pointer_x, m_pointer_y);
      return;
    }

    // Contact avatar & online indicator dot.
    fill_rounded_rect (dl, l.taxi, 13.f * u::pt, medal_gold, alpha);
    if (font)
      font->draw (text,
                  points_value (l.taxi.x + l.taxi.w * .5f),
                  points_value (l.taxi.y + 17.f * u::pt),
                  "Taxi",
                  make_style (12.f * u::pt, screen_bg, alpha),
                  render::TextAlign::Center);
    fill_rounded_rect (dl, l.camera, 13.f * u::pt, chip_hover, alpha);
    if (font)
      font->draw (text,
                  points_value (l.camera.x + l.camera.w * .5f),
                  points_value (l.camera.y + 17.f * u::pt),
                  "Camera",
                  make_style (12.f * u::pt, text_bright, alpha),
                  render::TextAlign::Center);
    const bool has_peers = !ctx.peers.empty ();
    const DisplayColor contact_col =
      has_peers ? ctx.peers.front ().jacket : freja_green;
    const std::string contact_name =
      !has_peers ? "Freja"
      : ctx.peers.size () == 1
        ? ctx.peers.front ().name
        : "Friends (" + std::to_string (ctx.peers.size ()) + ")";
    std::string status_sub;
    if (m_friend_typing) {
      status_sub = "typing...";
    } else if (has_peers) {
      status_sub = ctx.peers.size () == 1
                     ? "Live · " +
                         format_distance_short (ctx.peers.front ().distance) +
                         " away"
                     : "Live multiplayer chat";
    } else if (ctx.multiplayer_online) {
      status_sub = "Trail Buddy · LAN/Room ready";
    } else {
      status_sub = "Online · Trail Buddy";
    }

    const points_t av_cx = l.header.x + 26.0f * u::pt;
    const points_t av_cy = l.header.y + 0.5f * l.header.h;
    fill_circle (dl, av_cx, av_cy, 15.0f * u::pt, contact_col, alpha);
    fill_circle (dl,
                 av_cx + 10.5f * u::pt,
                 av_cy + 10.5f * u::pt,
                 5.0f * u::pt,
                 header_bg,
                 alpha);
    fill_circle (dl,
                 av_cx + 10.5f * u::pt,
                 av_cy + 10.5f * u::pt,
                 3.6f * u::pt,
                 online_mint,
                 alpha);

    // Quick-reply chips.
    auto replies = quick_replies (ctx);
    if (m_dispatch)
      replies[0] = touch ? "Respond" : "Respond [Tab]";
    for (std::size_t i = 0; i < 3; ++i) {
      const bool hov = l.chips[i].contains (m_pointer_x, m_pointer_y);
      fill_rounded_rect (dl,
                         l.chips[i],
                         13.0f * u::pt,
                         i == 0 && m_dispatch ? pin_teal
                                              : (hov ? chip_hover : chip_bg),
                         0.94f * alpha);
    }

    // Composer background, Pin button, Input field, and Send button.
    fill_rect (dl, l.composer, composer_bg, 0.96f * alpha);
    fill_rect (dl,
               { l.composer.x, l.composer.y, l.composer.w, 1.0f * u::pt },
               DisplayColor (0.20f, 0.25f, 0.34f),
               0.75f * alpha);
    const bool pin_hov = l.pin_btn.contains (m_pointer_x, m_pointer_y);
    fill_rounded_rect (dl,
                       l.pin_btn,
                       15.0f * u::pt,
                       pin_hov ? DisplayColor (0.14f, 0.68f, 0.64f) : pin_teal,
                       alpha);
    fill_rounded_rect (dl,
                       l.input_box,
                       15.0f * u::pt,
                       DisplayColor (0.06f, 0.08f, 0.12f),
                       0.98f * alpha);
    const bool can_send = !trim_copy (m_draft).empty ();
    const bool send_hov = l.send_btn.contains (m_pointer_x, m_pointer_y);
    fill_circle (dl,
                 l.send_btn.x + 0.5f * l.send_btn.w,
                 l.send_btn.y + 0.5f * l.send_btn.h,
                 0.5f * l.send_btn.w,
                 can_send
                   ? (send_hov ? DisplayColor (0.24f, 0.60f, 1.0f) : self_blue)
                   : DisplayColor (0.18f, 0.22f, 0.30f),
                 alpha);
    // Crisp white upward arrow inside Send button.
    const points_t sx = l.send_btn.x + 0.5f * l.send_btn.w;
    const points_t sy = l.send_btn.y + 0.5f * l.send_btn.h;
    dl.color (text_bright.red,
              text_bright.green,
              text_bright.blue,
              (can_send ? 1.0f : 0.45f) * alpha.numerical_value_in (one));
    dl.begin (render::Prim::Triangles);
    dl.vertex (points_value (sx), points_value (sy - 6.0f * u::pt));
    dl.vertex (points_value (sx - 5.2f * u::pt),
               points_value (sy + 0.5f * u::pt));
    dl.vertex (points_value (sx + 5.2f * u::pt),
               points_value (sy + 0.5f * u::pt));
    dl.end ();
    fill_rect (
      dl,
      { sx - 1.5f * u::pt, sy - 0.5f * u::pt, 3.0f * u::pt, 6.5f * u::pt },
      text_bright,
      (can_send ? 1.0f : 0.45f) * alpha);

    // Bottom home indicator pill.
    const points_t home_w = 96.0f * u::pt;
    fill_rounded_rect (dl,
                       { l.screen.x + 0.5f * (l.screen.w - home_w),
                         l.screen.y + l.screen.h - 8.0f * u::pt,
                         home_w,
                         3.6f * u::pt },
                       1.8f * u::pt,
                       DisplayColor (0.55f, 0.61f, 0.70f),
                       0.75f * alpha);

    // Chat message bubbles (laid out bottom-up inside l.chat_area).
    const render::TextStyle msg_style =
      make_style (12.0f * u::pt, text_bright, alpha);
    const render::TextStyle meta_style =
      make_style (9.5f * u::pt, text_dim, 0.90f * alpha, true);
    const points_t line_h = 15.5f * u::pt;
    const points_t bub_pad_x = 11.0f * u::pt;
    const points_t bub_pad_y = 7.5f * u::pt;
    const points_t max_bub_w = l.chat_area.w * 0.80f;
    const points_t max_text_w =
      std::max (40.0f * u::pt, max_bub_w - 2.0f * bub_pad_x);

    struct BubbleDraw {
      Rect rect;
      DisplayColor fill;
      bool from_self = false;
      bool show_sender = false;
      std::string sender;
      DisplayColor sender_col;
      std::string stamp;
      std::vector<std::string> lines;
    };
    std::vector<BubbleDraw> visible_bubbles;

    points_t cursor_y = l.chat_area.y + l.chat_area.h - 4.0f * u::pt + m_scroll;

    // Animated typing indicator bubble at the bottom while Freja composes.
    if (m_friend_typing) {
      const points_t tb_w = 56.0f * u::pt;
      const points_t tb_h = 28.0f * u::pt;
      const Rect tb {
        l.chat_area.x + 2.0f * u::pt, cursor_y - tb_h, tb_w, tb_h
      };
      if (tb.y >= l.chat_area.y &&
          tb.y + tb.h <= l.chat_area.y + l.chat_area.h + 2.0f * u::pt) {
        fill_rounded_rect (dl, tb, 14.0f * u::pt, bubble_in, 0.96f * alpha);
        for (int d = 0; d < 3; ++d) {
          const radians_t ph = (seconds_value (m_anim_clock) * 6.5f -
                                static_cast<float> (d) * 0.9f) *
                               u::rad;
          const points_t bob =
            (-2.2f * std::max (0.0f, libm::sin (ph))) * u::pt;
          fill_circle (dl,
                       tb.x + 15.0f * u::pt +
                         static_cast<float> (d) * 13.0f * u::pt,
                       tb.y + 0.5f * tb.h + bob,
                       3.0f * u::pt,
                       text_muted,
                       alpha);
        }
      }
      cursor_y -= tb_h + 10.0f * u::pt;
    }

    for (std::size_t rev = m_messages.size (); rev > 0; --rev) {
      const PhoneMessage& msg = m_messages[rev - 1];
      std::vector<std::string> lines =
        wrap_lines (font, msg.text, msg_style, max_text_w);
      if (lines.empty ())
        continue;
      points_t widest = 32.0f * u::pt;
      for (const std::string& ln : lines) {
        const points_t w = font
                             ? font->measure (ln, msg_style) * u::pt
                             : static_cast<float> (ln.size ()) * 6.8f * u::pt;
        widest = std::max (widest, w);
      }
      const bool show_sender =
        !msg.from_self &&
        (ctx.peers.size () > 1 || msg.sender == "Mission Control" ||
         (!ctx.peers.empty () && msg.sender != ctx.peers.front ().name));
      const points_t bub_w = std::min (max_bub_w, widest + 2.0f * bub_pad_x);
      const points_t bub_h =
        2.0f * bub_pad_y + static_cast<float> (lines.size ()) * line_h;
      const points_t stamp_h = 13.0f * u::pt;
      const points_t sender_h = show_sender ? 12.0f * u::pt : 0.0f * u::pt;

      const points_t bub_bottom = cursor_y - stamp_h;
      const points_t bub_top = bub_bottom - bub_h;
      const points_t block_top = bub_top - sender_h;

      if (block_top >= l.chat_area.y &&
          cursor_y <= l.chat_area.y + l.chat_area.h + 4.0f * u::pt) {
        const points_t bx =
          msg.from_self ? l.chat_area.x + l.chat_area.w - bub_w - 2.0f * u::pt
                        : l.chat_area.x + 2.0f * u::pt;
        const Rect br { bx, bub_top, bub_w, bub_h };
        const DisplayColor col = msg.is_location ? pin_teal
                                 : msg.from_self ? self_blue
                                                 : bubble_in;
        fill_rounded_rect (dl, br, 13.0f * u::pt, col, 0.96f * alpha);
        if (msg.is_location) {
          fill_rounded_rect (dl,
                             { bx + 4.0f * u::pt,
                               bub_top + 6.0f * u::pt,
                               3.0f * u::pt,
                               bub_h - 12.0f * u::pt },
                             1.5f * u::pt,
                             online_mint,
                             alpha);
        }
        visible_bubbles.push_back (BubbleDraw {
          .rect = br,
          .fill = col,
          .from_self = msg.from_self,
          .show_sender = show_sender,
          .sender = msg.sender,
          .sender_col = msg.avatar_color,
          .stamp = format_clock (msg.sent_clock),
          .lines = std::move (lines),
        });
      }
      cursor_y = block_top - 8.0f * u::pt;
      if (cursor_y < l.chat_area.y - 40.0f * u::pt)
        break;
    }

    if (!font)
      return;

    // Avatar initial, contact name, status line, and close 'x'.
    const render::TextStyle av_st =
      make_style (14.0f * u::pt, text_bright, alpha);
    const std::string_view av_ch = utf8::first (contact_name, "F");
    font->draw (text,
                points_value (av_cx),
                points_value (av_cy + 5.0f * u::pt),
                av_ch,
                av_st,
                render::TextAlign::Center);
    const render::TextStyle name_st =
      make_style (14.5f * u::pt, text_bright, alpha);
    font->draw (
      text,
      points_value (l.header.x + 49.0f * u::pt),
      points_value (l.header.y + 21.0f * u::pt),
      clip_head_to_width (
        font, contact_name, name_st, l.taxi.x - l.header.x - 54.f * u::pt),
      name_st,
      render::TextAlign::Left);
    const render::TextStyle sub_st = make_style (
      10.5f * u::pt, m_friend_typing ? online_mint : text_muted, alpha);
    font->draw (
      text,
      points_value (l.header.x + 49.0f * u::pt),
      points_value (l.header.y + 36.0f * u::pt),
      clip_head_to_width (
        font, status_sub, sub_st, l.taxi.x - l.header.x - 54.f * u::pt),
      sub_st,
      render::TextAlign::Left);
    // Render message bubble text & timestamps.
    for (const BubbleDraw& b : visible_bubbles) {
      if (b.show_sender) {
        const render::TextStyle s_st =
          make_style (10.0f * u::pt, b.sender_col, alpha);
        font->draw (text,
                    points_value (b.rect.x + 6.0f * u::pt),
                    points_value (b.rect.y - 3.0f * u::pt),
                    b.sender,
                    s_st,
                    render::TextAlign::Left);
      }
      points_t ly = b.rect.y + bub_pad_y + 11.0f * u::pt;
      for (const std::string& ln : b.lines) {
        font->draw (text,
                    points_value (b.rect.x + bub_pad_x),
                    points_value (ly),
                    ln,
                    msg_style,
                    render::TextAlign::Left);
        ly += line_h;
      }
      font->draw (text,
                  points_value (b.from_self ? b.rect.x + b.rect.w - 4.0f * u::pt
                                            : b.rect.x + 6.0f * u::pt),
                  points_value (b.rect.y + b.rect.h + 11.0f * u::pt),
                  b.stamp,
                  meta_style,
                  b.from_self ? render::TextAlign::Right
                              : render::TextAlign::Left);
    }

    // Quick-reply chip text.
    const render::TextStyle chip_st =
      make_style (10.0f * u::pt, text_bright, 0.94f * alpha);
    for (std::size_t i = 0; i < 3; ++i) {
      const Rect& cr = l.chips[i];
      const std::string label =
        clip_head_to_width (font,
                            replies[i],
                            chip_st,
                            std::max (10.0f * u::pt, cr.w - 10.0f * u::pt));
      font->draw (text,
                  points_value (cr.x + 0.5f * cr.w),
                  points_value (cr.y + 0.5f * cr.h + 3.8f * u::pt),
                  label,
                  chip_st,
                  render::TextAlign::Center);
    }

    // Pin button label & input composer text with blinking caret.
    const render::TextStyle pin_st =
      make_style (10.5f * u::pt, text_bright, alpha);
    font->draw (text,
                points_value (l.pin_btn.x + 0.5f * l.pin_btn.w),
                points_value (l.pin_btn.y + 0.5f * l.pin_btn.h + 3.8f * u::pt),
                "Pin",
                pin_st,
                render::TextAlign::Center);

    const points_t input_text_x = l.input_box.x + 10.0f * u::pt;
    const points_t input_text_y =
      l.input_box.y + 0.5f * l.input_box.h + 4.2f * u::pt;
    const points_t input_max_w =
      std::max (20.0f * u::pt, l.input_box.w - 20.0f * u::pt);
    const bool caret_on =
      std::fmod (seconds_value (m_anim_clock), 1.05f) < 0.58f;
    if (m_draft.empty ()) {
      const render::TextStyle ph_st =
        make_style (11.5f * u::pt, text_dim, 0.92f * alpha);
      const std::string ph =
        has_peers ? "Message friend..." : "Message Freja...";
      font->draw (text,
                  points_value (input_text_x),
                  points_value (input_text_y),
                  caret_on ? "| " + ph : ph,
                  ph_st,
                  render::TextAlign::Left);
    } else {
      const render::TextStyle draft_st =
        make_style (11.5f * u::pt, text_bright, alpha);
      const std::string shown (
        font->visible_tail (m_draft, draft_st, input_max_w - 6.0f * u::pt));
      font->draw (text,
                  points_value (input_text_x),
                  points_value (input_text_y),
                  caret_on ? shown + "|" : shown,
                  draft_st,
                  render::TextAlign::Left);
    }

    const auto foot_st = make_style (11.f * u::pt, medal_gold, alpha);
    font->draw (text,
                points_value (l.screen.x + 0.5f * l.screen.w),
                points_value (l.screen.y + l.screen.h - 13.5f * u::pt),
                "My city   /   " + balance (ctx.coins),
                foot_st,
                render::TextAlign::Center);
  }
}
