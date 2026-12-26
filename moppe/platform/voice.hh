#pragma once

#include <array>
#include <cstdint>

namespace moppe::platform {
  // One 20 ms frame of mono signed 16-bit little-endian PCM at 16 kHz.
  using VoiceFrame = std::array<std::uint8_t, 640>;

  struct Voice {
    virtual ~Voice () = default;
    virtual bool capture (VoiceFrame&) = 0;
    virtual void play (std::uint64_t player, const VoiceFrame&) = 0;
    virtual const char* status () const = 0;
  };

  // Owned by the desktop host. Only accessed from the game thread.
  inline Voice* voice = nullptr;
}
