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
      transcribing,
      thinking,
      compiling,
      applied,
      undone,
      saved,
      failed,
      video,
      transcript,
      recording
    } phase = idle;
    bool talk = false, undo = false, toggle = false, save = false;
    std::deque<std::string> trail;
    std::chrono::steady_clock::time_point sample {};
  };
  inline LiveEdit* live_edit = nullptr;
}
