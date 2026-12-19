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
  };
  std::optional<SandLever> lever_key (platform::Key);
  void change_tool (SandPlay&);
}
