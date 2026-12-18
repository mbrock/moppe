// Persistent desktop window geometry and fullscreen mode.
// Kept independent of SDL so parsing and precedence can be tested directly.
#pragma once

#include <moppe/platform/platform.hh>

#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

namespace moppe::platform::sdl {
  struct WindowState {
    bool fullscreen = true;
    int width = 1280;
    int height = 800;
    std::optional<int> x;
    std::optional<int> y;

    bool operator== (const WindowState&) const = default;
  };

  inline std::string format_window_state (const WindowState& state) {
    std::ostringstream out;
    out << "fullscreen " << (state.fullscreen ? 1 : 0) << '\n';
    out << "width " << state.width << '\n';
    out << "height " << state.height << '\n';
    if (state.x && state.y) {
      out << "x " << *state.x << '\n';
      out << "y " << *state.y << '\n';
    }
    return out.str ();
  }

  inline std::optional<WindowState> parse_window_state (std::string_view text) {
    WindowState state;
    bool has_fullscreen = false;
    bool has_width = false;
    bool has_height = false;
    std::istringstream input { std::string (text) };
    std::string line;
    while (std::getline (input, line)) {
      std::istringstream fields (line);
      std::string key;
      if (!(fields >> key))
        continue;
      if (key == "fullscreen") {
        std::string value;
        if (!(fields >> value))
          continue;
        if (value == "1" || value == "true") {
          state.fullscreen = true;
          has_fullscreen = true;
        } else if (value == "0" || value == "false") {
          state.fullscreen = false;
          has_fullscreen = true;
        }
      } else if (key == "width") {
        int value = 0;
        if ((fields >> value) && value >= 64 && value <= 16384) {
          state.width = value;
          has_width = true;
        }
      } else if (key == "height") {
        int value = 0;
        if ((fields >> value) && value >= 64 && value <= 16384) {
          state.height = value;
          has_height = true;
        }
      } else if (key == "x") {
        int value = 0;
        if (fields >> value)
          state.x = value;
      } else if (key == "y") {
        int value = 0;
        if (fields >> value)
          state.y = value;
      }
    }
    if (!has_fullscreen && !(has_width && has_height))
      return std::nullopt;
    if (has_width != has_height) {
      state.width = 1280;
      state.height = 800;
    }
    if (!state.x || !state.y) {
      state.x.reset ();
      state.y.reset ();
    }
    return state;
  }

  inline std::optional<WindowState>
  load_window_state (const std::string& path) {
    std::ifstream input (path);
    if (!input)
      return std::nullopt;
    std::ostringstream buffer;
    buffer << input.rdbuf ();
    return parse_window_state (buffer.str ());
  }

  inline bool save_window_state (const std::string& path,
                                 const WindowState& state) {
    std::ofstream output (path);
    if (!output)
      return false;
    output << format_window_state (state);
    return bool (output);
  }

  inline WindowState
  resolve_window_state (const Config& config,
                        const std::optional<WindowState>& saved) {
    WindowState state {
      .fullscreen = config.fullscreen,
      .width = config.width,
      .height = config.height,
      .x = config.x,
      .y = config.y,
    };
    if (!config.remember_window || !saved)
      return state;
    if (!config.explicit_fullscreen)
      state.fullscreen = saved->fullscreen;
    if (!config.explicit_size) {
      state.width = saved->width;
      state.height = saved->height;
      state.x = saved->x;
      state.y = saved->y;
    }
    return state;
  }
}
