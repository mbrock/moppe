#pragma once

#include <moppe/utf8.hh>

#include <filesystem>
#include <string>
#include <string_view>

namespace moppe::game {
  bool save_shot_sidecar (std::filesystem::path image, std::string_view json);

  // The unannotated shot is already safe on disk while the player types.
  // Never look at the live game or its camera again when adding the note.
  struct SnapshotNote {
    std::filesystem::path image;
    std::string original;
    std::string message;
    static constexpr std::size_t limit = 512;

    void append (std::string_view input) {
      utf8::append_line (message, input, limit, true);
    }
    void backspace () {
      utf8::pop (message);
    }

    std::string annotated () const;
    bool save () const;
  };
}
