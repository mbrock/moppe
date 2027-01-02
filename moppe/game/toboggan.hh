#pragma once

#include <moppe/game/action_wheel.hh>
#include <moppe/shared/site_frame.hh>

#include <deque>

namespace moppe::render {
  class DrawList;
  class Renderer;
}
namespace moppe::game {
  struct WorldGround;
  struct FrameViewInput;
  struct InputFrame;

  // The lip is the origin. The last stretch points out over the lake.
  struct Toboggan {
    SiteFrame site;
    meters_t rise = 12.f * u::m;
    static std::optional<Toboggan> find (const WorldGround&);
    static constexpr auto start = -64.f * u::m;
    // Keep the return wheel clear of the kiosk counter and its customers.
    static constexpr auto tow_offset = 10.f * u::m;
    static meters_t line (meters_t z);
    meters_t bed (meters_t z) const;
    meters_t deck (meters_t z) const;
    radians_t tilt (meters_t z) const;
    meters_t landing () const;
    enum class View { away, gate, ride, bend, shore, bus, boat };
    View view = View::away;
    bool active () const {
      return view != View::away;
    }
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
    std::optional<seconds_t> trailer;
    void direct (seconds_t dt);
    bool open = false, manual = false, reserved = false;
    int rider = 0, player = 0, batch = 0;
    meters_t bus = -36.f * u::m, boat = 6.f * u::m;
    seconds_t stop {};
    struct Guest {
      int id;
      bool ice;
    };
    std::deque<Guest> visitors;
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
      brake
    };
    std::vector<Action> choices;
    Sheet menu (Action page);
    void act (Action);
    void step (seconds_t, const InputFrame&);
    void frame (FrameViewInput&) const;
    void draw (render::Renderer&, render::DrawList&, position_t eye) const;
    displacement_t sled () const;
  };
}
