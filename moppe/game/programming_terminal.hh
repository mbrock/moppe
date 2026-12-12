#ifndef MOPPE_GAME_PROGRAMMING_TERMINAL_HH
#define MOPPE_GAME_PROGRAMMING_TERMINAL_HH

// Interactive computer workstation & 3-dish rooftop radar console inside the
// Programming House above the 5-bay trailhead garage.
//
// Offers four switched workstation views:
// - Radar: live rotating PPI radar scope linked to the 3 rooftop dishes
//   (vehicles & aircraft, wildlife herds, named landmarks & sanctuaries,
//   active wildfires & mushroom patches). Selecting a blip and locking it
//   slews the rooftop parabolic dish toward its bearing, fires an expanding
//   3D radar pulse, marks it on the HUD & map, and logs a discovery once the
//   player reaches it in the world.
// - Control: live world & base systems (time of day, clock freeze, weather
//   override, fire-bay roll-up door & alarm, rooftop radar spin mode,
//   wildfire drill alert, and Trail 90 recall).
// - Shell: interactive MoppeOS command prompt with typing, command history,
//   clickable quick commands, live `scan`/`track`/`time`/`weather`/`compile`/
//   `message`/`matrix` commands.
// - Snake: playable retro arcade Snake mini-game right on the computer screen.

#include <moppe/color.hh>
#include <moppe/game/weather.hh>
#include <moppe/gfx/math.hh>
#include <moppe/platform/platform.hh>
#include <moppe/render/draw.hh>
#include <moppe/render/text.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace moppe::game {
  enum class RadarCategory : std::uint8_t {
    all,
    vehicles,
    wildlife,
    places,
    nature,
  };

  struct RadarContact {
    std::string id;
    std::string name;
    std::string detail;
    RadarCategory category = RadarCategory::places;
    position_t world_position = position (Vec3 ());
    plan_displacement_t offset_from_radar =
      plan_displacement (0.0f * u::m, 0.0f * u::m);
    meters_t distance = 0.0f * u::m;
    // Compass bearing in degrees: 0 = North (-Z), 90 = East (+X).
    degrees_t bearing = 0.0f * u::deg;
    DisplayColor color { 0.24f, 0.94f, 0.78f };
    proportion_t signal_strength = 1.0f * proportion[one];
  };

  struct RadarTrack {
    bool active = false;
    std::string id;
    std::string name;
    std::string detail;
    RadarCategory category = RadarCategory::places;
    position_t target_position = position (Vec3 ());
    DisplayColor color { 0.24f, 0.96f, 0.80f };
    int found_count = 0;
    std::string last_found_name;
    seconds_t found_banner_age = 100.0f * u::s;
  };

  // Live commands from the Programming House computer to the 3 rooftop radars.
  struct RadarDishCommand {
    scale_factor_t spin_multiplier = 1.0f * scale_factor[one];
    // World-space compass bearing (0 = North/-Z, 90 = East/+X) when locked.
    std::optional<degrees_t> locked_world_bearing;
    seconds_t pulse_age = 100.0f * u::s;
  };

  struct TerminalContext {
    position_t radar_origin = position (Vec3 ());
    position_t player_position = position (Vec3 ());
    plan_extent_t period = plan_extent (0.0f * u::m, 0.0f * u::m);
    hours_t clock = 9.25f * u::h;
    bool clock_frozen = false;
    std::optional<SkyKind> weather_override;
    proportion_t rain = 0.0f * proportion[one];
    proportion_t cloudiness = 0.2f * proportion[one];
    bool garage_door_open = false;
    bool fire_alarm = false;
    int active_wildfires = 0;
    int active_fire_clusters = 0;
    int animal_count = 0;
    int mushroom_count = 0;
    std::uint32_t world_seed = 0;
    bool in_vehicle = false;
    std::vector<RadarContact> contacts;
  };

  struct TerminalAction {
    bool closed = false;
    std::optional<hours_t> set_clock_hour;
    std::optional<bool> set_clock_frozen;
    bool clear_weather_override = false;
    std::optional<SkyKind> set_weather_override;
    std::optional<bool> set_garage_door;
    std::optional<bool> set_fire_alarm;
    bool trigger_radar_pulse = false;
    bool trigger_wildfire = false;
    bool recall_bike = false;
    std::optional<std::string> broadcast_message;
    std::optional<plan_position_t> set_map_waypoint;
    bool clear_map_waypoint = false;
  };

  struct ShellLine {
    std::string text;
    DisplayColor color { 0.78f, 0.92f, 0.88f };
  };

  class ProgrammingTerminal {
  public:
    enum class Tab : std::uint8_t { radar, control, shell, snake };

    static constexpr std::size_t max_input_bytes = 96;
    static constexpr std::size_t max_shell_lines = 48;

    ProgrammingTerminal ();

    bool open () const noexcept {
      return m_open;
    }

    Tab active_tab () const noexcept {
      return m_tab;
    }

    RadarCategory radar_category () const noexcept {
      return m_category;
    }

    meters_t radar_range () const noexcept {
      return k_ranges[static_cast<std::size_t> (m_range_index)];
    }

    degrees_t sweep () const noexcept {
      return m_sweep_deg;
    }

    std::vector<const RadarContact*>
    filtered_contacts (const TerminalContext& ctx) const;

    const RadarTrack& track () const noexcept {
      return m_track;
    }

    RadarDishCommand dish_command () const noexcept;

    bool is_discovered (const std::string& id) const {
      return m_discovered.contains (id);
    }

    int discovered_count () const noexcept {
      return static_cast<int> (m_discovered.size ());
    }

    const std::vector<ShellLine>& shell_lines () const noexcept {
      return m_shell_lines;
    }

    const std::string& shell_input () const noexcept {
      return m_shell_input;
    }

    int snake_score () const noexcept {
      return m_snake_score;
    }

    int snake_high_score () const noexcept {
      return m_snake_high_score;
    }

    bool snake_game_over () const noexcept {
      return m_snake_dead;
    }

    void open_view (Tab tab, const TerminalContext& ctx);
    void close ();
    void set_tab (Tab tab);

    // Advances sweep rotation, pulse timers, build logs, Snake gameplay, and
    // live radar target tracking / discovery arrival detection.
    void tick (seconds_t dt, const TerminalContext& ctx);

    // Trigger a radar sweep pulse (expanding wave on scope and in 3D).
    void trigger_pulse ();

    // Locks radar onto contact `id` (if found in `ctx`) and returns the
    // resulting action (waypoint + pulse).
    TerminalAction lock_contact_by_id (const std::string& id,
                                       const TerminalContext& ctx);
    TerminalAction clear_lock ();

    // Executes a MoppeOS shell command line and returns any world action.
    TerminalAction execute_shell_command (std::string_view raw,
                                          const TerminalContext& ctx);

    // Keyboard & text input while the terminal overlay is open.
    void text_input (const char* utf8);
    TerminalAction
    handle_key (platform::Key k, bool down, const TerminalContext& ctx);

    // Pointer input while the terminal overlay is open.
    void handle_pointer_move (points_t x, points_t y) noexcept;
    void handle_pointer_scroll (platform::wheel_travel_t delta) noexcept;
    TerminalAction handle_pointer_button (platform::PointerButton button,
                                          bool down,
                                          points_t x,
                                          points_t y,
                                          points_t width,
                                          points_t height,
                                          const TerminalContext& ctx);

    // Draws the full widescreen Programming House computer overlay when open.
    void draw (render::DrawList& dl,
               render::TextList& text,
               const render::Font* font,
               points_t width,
               points_t height,
               const TerminalContext& ctx) const;

    // Draws the compact live HUD radar lock readout & discovery banner when
    // exploring outside the computer screen.
    void draw_hud_tracker (render::DrawList& dl,
                           render::TextList& text,
                           const render::Font* font,
                           points_t width,
                           points_t height,
                           const position_t& player,
                           const plan_extent_t& period) const;

    // Resets per-world tracking state when regenerating a world.
    void reset_for_new_world ();

    // Compass bearing helper: 0 deg = North (-Z), 90 deg = East (+X).
    static degrees_t compass_bearing (const plan_displacement_t& offset);
    static const char* cardinal_label (degrees_t bearing);

  private:
    static constexpr std::array<meters_t, 4> k_ranges {
      500.0f * u::m,
      1800.0f * u::m,
      4500.0f * u::m,
      10000.0f * u::m,
    };

    void clamp_selection (const std::vector<const RadarContact*>& list);
    void push_shell (std::string line, DisplayColor color);
    void reset_snake ();
    void step_snake ();
    void spawn_snake_food ();

    bool m_open = false;
    Tab m_tab = Tab::radar;
    RadarCategory m_category = RadarCategory::all;
    int m_range_index = 2; // 4.5 km default
    int m_selected_contact = 0;
    int m_contact_scroll = 0;

    seconds_t m_clock = 0.0f * u::s;
    degrees_t m_sweep_deg = 0.0f * u::deg;
    seconds_t m_pulse_age = 100.0f * u::s;
    scale_factor_t m_radar_spin = 1.0f * scale_factor[one];

    RadarTrack m_track;
    std::set<std::string> m_discovered;
    std::optional<degrees_t> m_locked_bearing;

    // MoppeOS Shell state.
    std::vector<ShellLine> m_shell_lines;
    std::vector<std::string> m_shell_history;
    int m_history_cursor = -1;
    std::string m_shell_input;
    bool m_matrix_rain = false;
    bool m_building = false;
    seconds_t m_build_timer = 0.0f * u::s;
    int m_build_stage = 0;

    // Playable retro Snake mini-game (22 x 14 grid).
    static constexpr int k_snake_cols = 22;
    static constexpr int k_snake_rows = 14;
    struct GridCell {
      int x = 0;
      int y = 0;
      bool operator== (const GridCell& o) const noexcept = default;
    };
    std::vector<GridCell> m_snake;
    GridCell m_snake_dir { 1, 0 };
    GridCell m_snake_next_dir { 1, 0 };
    GridCell m_snake_food { 14, 7 };
    seconds_t m_snake_accum = 0.0f * u::s;
    int m_snake_score = 0;
    int m_snake_high_score = 0;
    bool m_snake_dead = false;
    bool m_snake_paused = false;
    std::uint32_t m_snake_rng = 0x5A17BEEFu;

    points_t m_pointer_x = -1000.0f * u::pt;
    points_t m_pointer_y = -1000.0f * u::pt;
  };
}

#endif
