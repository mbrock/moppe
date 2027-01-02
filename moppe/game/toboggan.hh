#pragma once

#include <moppe/game/action_wheel.hh>
#include <moppe/gfx/mat4.hh>
#include <moppe/shared/site_frame.hh>

#include <array>
#include <cstdint>
#include <span>

namespace moppe::render {
  class DrawList;
  class Renderer;
}
namespace moppe::game {
  struct WorldGround;
  struct FrameViewInput;
  struct InputFrame;

  struct CompanionSnapshot;
  struct RunState {
    static constexpr auto start = -64.f * u::m;
    enum class View { away, gate, ride, bend, shore, bus, boat };
    struct Works {
      int bank = 0, ramp = 0, raft = 0;
      bool lift = false, kiosk = false, queue = false;
    } works;
    std::optional<Works> undo;
    enum class Phase {
      ready,
      running,
      missed,
      flying,
      berries,
      splash,
      landed,
      hauling
    };
    Phase phase = Phase::ready;
    meters_t z = start, height {}, offset {}, splash {};
    speed_t speed {}, vertical {};
    seconds_t age {}, clock {};
    bool open = false, manual = false;
    int rider = 0, batch = 0;
    meters_t bus = -36.f * u::m, boat = 6.f * u::m;
    seconds_t stop {};
    struct Guest {
      int id;
      bool ice;
    };
    std::vector<Guest> visitors;
    int arriving = 0;
    bool buying = false;
    enum Action {
      ride,
      send,
      build,
      operate,
      watch,
      leave,
      bank,
      ramp,
      raft,
      lift,
      kiosk,
      queue,
      reverse,
      invite,
      lever,
      drive,
      rescue,
      next,
      reserve,
      brake,
      sit
    };
    std::uint64_t seat = 0;
    struct Receipt {
      std::uint64_t player = 0;
      std::uint32_t serial = 0;
    };
    std::vector<Receipt> receipts;
  };

  struct RunSignal : RunState {
    bool host = false;
    View view = View::away;
    control_signal_t throttle {};
    std::uint32_t serial = 0;
    Action request = watch;
  };

  // The lip is the origin. The last stretch points out over the lake.
  struct Toboggan : RunSignal {
    SiteFrame site;
    meters_t rise = 12.f * u::m;
    static std::optional<Toboggan> find (const WorldGround&);
    // Keep the return wheel clear of the kiosk counter and its customers.
    static constexpr auto tow_offset = 10.f * u::m;
    static meters_t line (meters_t z);
    meters_t bed (meters_t z) const;
    meters_t deck (meters_t z) const;
    direction_t tangent (meters_t z) const;
    // Ground under the straight escape from the bend, sampled at the site.
    static constexpr auto bend = -42.f * u::m;
    std::array<meters_t, 14> runout {};
    meters_t ground_at (meters_t z) const;
    static constexpr auto freeboard = .42f * u::m;
    meters_t heave () const;
    radians_t tilt (meters_t z) const;
    meters_t landing () const;
    bool active () const {
      return view != View::away;
    }
    std::optional<seconds_t> trailer;
    void direct (seconds_t dt);
    bool reserved = false;
    int player = 0;
    std::uint64_t me = 0;
    bool slowing = false;
    bool brake_for_turn = false;
    seconds_t brake_left {};
    std::optional<control_signal_t> bus_input, boat_input;
    void meet (std::uint64_t, std::span<const CompanionSnapshot>);
    void choose (Action);
    void apply (Action, std::uint64_t);
    std::vector<Action> choices;
    Sheet menu (Action page);
    void act (Action);
    void step (seconds_t, const InputFrame&);
    void advance_sled (seconds_t, bool braking);
    void frame (FrameViewInput&) const;
    void draw (render::Renderer&, render::DrawList&, position_t eye) const;
    displacement_t sled () const;
    Mat4 sled_frame () const;
  };
}
