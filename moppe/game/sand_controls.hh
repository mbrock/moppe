#pragma once

#include <moppe/platform/platform.hh>
#include <moppe/shared/sand_play.hh>

#include <optional>

namespace moppe::render {
  class Renderer;
}

namespace moppe::game::sand {
  // One layout drives both the touch targets and their labels. The six
  // levers in the bottom row are only live when seated.
  struct Controls {
    points_t middle, width, top, bottom, change_at, exit_at, pitch;
    explicit Controls (const render::Renderer*);
    points_t centre (SandLever) const;
    bool change (points_t x, points_t y) const;
    bool exit (points_t x, points_t y) const;
    std::optional<SandLever> lever (points_t x, points_t y) const;
    int country_button (points_t x, points_t y) const;
    struct Button {
      points_t x, y, slot;
    };
    Button country_pad (int i) const;
    Button country_goal () const;
  };
  constexpr std::array country_keys {
    platform::Key::Left,  platform::Key::Right, platform::Key::Up,
    platform::Key::A,     platform::Key::D,     platform::Key::Space,
    platform::Key::Down,  platform::Key::H,     platform::Key::Tab,
    platform::Key::Enter, platform::Key::C,     platform::Key::R,
    platform::Key::Escape
  };
  // GamepadMapper's edges, in country::Control order. A also emits
  // Restart; only its E edge belongs to the jump.
  constexpr std::array country_pad_keys {
    platform::Key::Left,  platform::Key::Right, platform::Key::E,
    platform::Key::R,     platform::Key::T,     platform::Key::Space,
    platform::Key::Down,  platform::Key::B,     platform::Key::Tab,
    platform::Key::Cheat, platform::Key::Up,    platform::Key::Shift,
    platform::Key::Mount
  };
  std::optional<SandLever> lever_key (platform::Key);
  void change_tool (SandPlay&);
}
