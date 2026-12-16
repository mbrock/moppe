// The pointer belongs to the drawable viewport, not its letterbox bars.
// Keep this decision independent of SDL so it can also run without a window.
#pragma once

#include <moppe/platform/platform.hh>

namespace moppe::platform::sdl {
  struct CursorView {
    points_t width {}, height {};
    bool draws = false;
    bool relative = false;
    bool focused = false;
    bool automated = false;
    bool using_mouse = false;

    struct Choice {
      bool hide_system = false;
      std::optional<CursorPosition> tip;
    };

    Choice choose (CursorPosition mouse,
                   std::optional<CursorPosition> staged = {}) const {
      // Relative mode owns cursor visibility itself.
      if (!draws || relative)
        return {};
      const auto inside = [&] (CursorPosition p) {
        return p.x >= points_t {} && p.x < width && p.y >= points_t {} &&
               p.y < height;
      };
      // A film may have no window at all. Never change the operator's
      // system cursor, and never leak a real mouse into the recording.
      if (!automated) {
        if (!focused || !inside (mouse))
          return {};
        // Touch and gamepad play need neither an arrow nor a compass needle.
        if (!staged && using_mouse)
          staged = mouse;
      }
      if (staged && !inside (*staged))
        staged.reset ();
      return { !automated, staged };
    }
  };
}
