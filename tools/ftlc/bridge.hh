#pragma once

#include <moppe/platform/sdl/sdl.hh>
#include <moppe/terrain/gpu_evolution.hh>

namespace moppe::nhal {
  enum Operation {
    open_device = -1,
    close_device = -2,
    readback = -3,
    progress = -4,
    denoise = -5,
    timings = -6,
  };

  // No owning library types, exceptions or vtables cross the boundary.
  // Both pinned libraries represent dynamic spans and views as pointer,
  // length. Check the packet sizes in the dispatcher too.
  struct Open {
    SDL_Window* window;
    unsigned width, height;
    void* device;
    char backend[128], adapter[256];
    unsigned frames;
    bool first;
    std::uint64_t limit;
  };

  struct Readback {
    CaptureRegion region;
    void* context;
    void (*done) (void*, const Capture*);
  };

  struct Progress {
    FrameProgress value;
    bool available;
  };
  struct Denoise {
    const TemporalSize* size;
    bool supported;
  };
  struct Timings {
    struct Entry {
      const char* label;
      double milliseconds;
      bool temporal_scale;
    };
    Entry entries[64]; // Metal's max_timed_passes
    std::size_t count;
  };

#include <packets.inc>
}
