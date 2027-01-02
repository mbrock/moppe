#pragma once

#include <chrono>
#include <deque>
#include <string>

namespace moppe::platform {
  // Main-thread exchange between the desktop editor and the game's HUD.
  struct LiveEdit {
    enum Phase {
      idle,
      listening,
      thinking,
      compiling,
      applied,
      undone,
      saved,
      failed,
      video,
      transcript,
      recording,
      inspecting,
      reply,
      rebuild,
      building,
      ready,
      restarting,
      preview
    } phase = idle;
    bool talk = false, undo = false, toggle = false, save = false;
    std::string detail, query, answer, scene, location, spoken, comment;
    std::chrono::steady_clock::time_point started {};
    std::chrono::steady_clock::time_point hold {};
    bool gamepad = false, in_space = false;
    std::deque<std::string> trail;
    std::chrono::steady_clock::time_point sample {};
  };
  inline LiveEdit* live_edit = nullptr;
}
