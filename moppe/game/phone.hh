#ifndef MOPPE_GAME_PHONE_HH
#define MOPPE_GAME_PHONE_HH

// In-game smartphone for chatting with your friend.
//
// Works seamlessly both in live multiplayer (sending and receiving UTF-8 chat
// messages over CompanionLink to connected friends, tagged with each peer's
// jacket colour) and in solo play (chatting with your context-aware trail
// buddy Freja, who reacts to your vehicle, altitude, speed, weather, fires,
// and nearest named place). Supports free keyboard typing, quick-reply chips,
// one-click live location pins, smooth slide animation, and incoming-message
// notification banners when tucked away.

#include <moppe/color.hh>
#include <moppe/game/arcade.hh>
#include <moppe/game/city_style.hh>
#include <moppe/game/doing.hh>
#include <moppe/game/freja.hh>
#include <moppe/game/trail_goals.hh>
#include <moppe/gfx/math.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace moppe::game {
  std::string travel_label (Doing doing);
  std::string dispatch_pin (plan_position_t at, std::string_view label);
  std::string clip_head_to_width (const render::Font* font,
                                  const std::string& text,
                                  const render::TextStyle& style,
                                  points_t max_w);

  struct PhonePeerInfo {
    std::uint64_t player = 0;
    std::string name;
    DisplayColor jacket { 0.24f, 0.72f, 0.42f };
    Doing doing = Doing::on_foot ();
    meters_t distance = 0.0f * u::m;
  };

  struct PhoneContext {
    Doing doing = Doing::on_foot ();
    kilometres_per_hour_t speed = 0.0f * (u::km / u::h);
    meters_t altitude_agl = 0.0f * u::m;
    meters_t elevation_asl = 0.0f * u::m;
    std::string nearest_place;
    std::string destination;
    bool on_moon = false;
    meters_t place_distance = 0.0f * u::m;
    meters_t dist_from_home = 0.0f * u::m;
    hours_t clock = 10.5f * u::h;
    proportion_t rain = 0.0f * proportion[one];
    proportion_t cloudiness = 0.2f * proportion[one];
    int basket_mushrooms = 0;
    int basket_eggs = 0;
    int fish_total = 0;
    int wildfire_count = 0;
    int wildfire_clusters = 0;
    bool camping = false;
    bool multiplayer_online = false;
    DisplayColor self_jacket { 0.22f, 0.50f, 0.88f };
    std::vector<PhonePeerInfo> peers;
    struct Stop {
      const char* name;
      plan_position_t at;
      std::optional<direction_t> facing {};
    };
    std::vector<Stop> taxi_stops;
    CityStyle city_style;
    int coins = 0;
    bool has_city = false;
  };

  struct PhoneMessage {
    std::string sender;
    std::string text;
    DisplayColor avatar_color { 0.24f, 0.74f, 0.44f };
    bool from_self = false;
    bool is_location = false;
    hours_t sent_clock = 10.5f * u::h;
  };

  struct PhoneSendEvent {
    std::uint32_t seq = 0;
    std::string text;
    std::optional<plan_position_t> accepted_pin;
    std::optional<std::size_t> decoration;
  };

  class Phone {
  public:
    Phone () = default;
    explicit Phone (Freja freja) : m_freja (std::move (freja)) {}
    void remember (std::string event);

    static constexpr std::size_t max_draft_bytes = 112;
    static constexpr std::size_t max_messages = 64;

    TrailGoals& goals () {
      return m_goals;
    }
    bool open () const noexcept {
      return m_open;
    }

    bool camera () const {
      return m_open && m_app == App::camera;
    }
    bool taxi () const {
      return m_open && m_app == App::taxi;
    }
    std::optional<PhoneContext::Stop> take_arrival ();
    CityStyle preview (CityStyle style) const {
      if (m_open && m_app == App::city && !style.owned[m_selection])
        style.active[m_selection] = true;
      return style;
    }
    bool selfie () const {
      return camera () && m_selfie;
    }
    bool take_photo () {
      if (!camera () || !m_shutter)
        return false;
      m_shutter = false;
      m_flash = .65f * u::s;
      return true;
    }

    bool visible () const noexcept {
      return m_open || m_slide > 0.01f * proportion[one];
    }

    int unread_count () const noexcept {
      return m_unread;
    }

    bool friend_typing () const noexcept {
      return m_friend_typing;
    }

    const std::string& draft () const noexcept {
      return m_draft;
    }

    const std::vector<PhoneMessage>& messages () const noexcept {
      return m_messages;
    }

    // Opens or puts away the phone; opening marks messages read and ensures
    // your friend has greeted you when starting a solo conversation.
    void set_open (bool open, const PhoneContext& ctx);
    void toggle (const PhoneContext& ctx) {
      set_open (!m_open, ctx);
    }

    // Advances slide/typing animations and delivers scheduled solo friend
    // replies when their natural typing delay completes.
    void tick (seconds_t dt, const PhoneContext& ctx);

    // Sends a player message right away (from typed draft, quick-reply chip,
    // or tests). Returns a PhoneSendEvent to broadcast when multiplayer peers
    // or a link is active.
    std::optional<PhoneSendEvent> send_message (std::string_view text,
                                                const PhoneContext& ctx,
                                                bool is_location = false);

    // Formats and sends a live location + vehicle status pin bubble.
    std::optional<PhoneSendEvent> share_location (const PhoneContext& ctx);

    // Delivers a chat message received from a connected multiplayer friend.
    void receive_peer_message (std::string sender,
                               DisplayColor jacket_color,
                               std::string text,
                               hours_t clock);

    // Handles UTF-8 typed characters while the phone is open.
    void text_input (const char* utf8);

    // Handles key presses while the phone is open (Enter sends, Backspace
    // erases one UTF-8 codepoint, Up/Down scroll history, Esc puts phone
    // away). Returns any outgoing message to transmit on the wire.
    std::optional<PhoneSendEvent>
    handle_key (platform::Key k, bool down, const PhoneContext& ctx);

    void handle_pointer_move (points_t x, points_t y) noexcept;
    void handle_pointer_scroll (platform::wheel_travel_t delta) noexcept;

    // Handles mouse clicks on quick-reply pills, Pin button, Send button,
    // Close button, or outside the handset to tuck it away.
    std::optional<PhoneSendEvent>
    handle_pointer_button (platform::PointerButton button,
                           bool down,
                           points_t x,
                           points_t y,
                           points_t width,
                           points_t height,
                           const PhoneContext& ctx);

    // Draws the smartphone handset UI when open or sliding in/out, and draws
    // the top-right incoming-message banner when closed.
    void draw (render::DrawList& dl,
               render::TextList& text,
               const render::Font* font,
               points_t width,
               points_t height,
               const PhoneContext& ctx) const;

    // Returns 3 context-aware quick-reply labels for the current moment.
    static std::array<std::string, 3> quick_replies (const PhoneContext& ctx);

    // Formats a compact live location & vehicle pin string.
    static std::string format_location_pin (const PhoneContext& ctx);

    // Generates a lively, world-aware reply from your solo friend Freja.
    static std::string build_friend_reply (std::string_view incoming,
                                           const PhoneContext& ctx,
                                           std::uint32_t turn_index);

    // Resets transient draft/animation state when regenerating a world.
    void reset_for_new_world ();

    void clear_dispatch () {
      m_dispatch.reset ();
    }

  private:
    PhoneSendEvent respond (const PhoneContext& ctx);
    std::optional<plan_position_t> m_dispatch;
    void push_message (PhoneMessage msg);
    void schedule_friend_reply (std::string_view player_text,
                                const PhoneContext& ctx);
    void ensure_greeting (const PhoneContext& ctx);

    enum class App { chat, games, goals, camera, taxi, city };
    std::size_t m_selection = 0;
    std::optional<PhoneContext::Stop> m_trip;
    seconds_t m_elapsed {};
    bool m_selfie = false, m_shutter = false;
    seconds_t m_flash {};
    void switch_app (App app);
    TrailGoals m_goals;
    Arcade m_arcade;
    App m_app = App::chat;
    bool m_open = false;
    bool m_greeted = false;
    proportion_t m_slide = 0.0f * proportion[one];
    seconds_t m_anim_clock = 0.0f * u::s;
    std::string m_draft;
    std::vector<PhoneMessage> m_messages;
    int m_unread = 0;
    points_t m_scroll = 0.0f * u::pt;
    points_t m_pointer_x = -1000.0f * u::pt;
    points_t m_pointer_y = -1000.0f * u::pt;
    std::uint32_t m_next_seq = 1;
    std::uint32_t m_reply_turn = 0;

    bool m_friend_typing = false;
    seconds_t m_reply_timer = 0.0f * u::s;
    std::string m_fallback;
    Freja m_freja;
    struct Exchange {
      std::string question, answer;
    };
    std::vector<Exchange> m_history;
    std::vector<std::string> m_adventures;
    std::future<std::string> m_reply;
    std::chrono::steady_clock::time_point m_deadline {};
    void ask_freja (const PhoneContext& ctx, std::string_view text);
    std::optional<std::string> poll_freja ();

    seconds_t m_toast_age = 100.0f * u::s;
    std::string m_toast_sender;
    std::string m_toast_text;
    DisplayColor m_toast_color { 0.24f, 0.74f, 0.44f };
  };
}

#endif
