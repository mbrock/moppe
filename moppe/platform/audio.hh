#pragma once

#include <array>
#include <span>

namespace moppe::platform {
  class Audio {
  public:
    static constexpr int rate = 48000;
    using Stereo = std::array<float, 2>;
    // One consumer, independent of the frame clock. The host stops the
    // stream before releasing the game that owns it.
    virtual void mix (std::span<Stereo> frames) = 0;
    virtual ~Audio () = default;
  };
}
