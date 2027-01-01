#include "bridge.hh"

#include <SDL3/SDL.h>
#include <dlfcn.h>

void* native_symbol (const char* name) {
  static void* library = dlopen (MOPPE_METAL_LIBRARY, RTLD_NOW);
  if (!library)
    throw std::runtime_error (dlerror ());
  void* address = dlsym (library, name);
  if (!address)
    throw std::runtime_error (dlerror ());
  return address;
}

namespace moppe::nhal {
  class Metal final : public Device {
    Open m_open {};
    mutable std::array<PassTiming, 64> m_timings;
    using Done = std::function<void (const Capture&)>;

    static void complete (void* context, const Capture* image) {
      std::unique_ptr<Done> done (static_cast<Done*> (context));
      (*done) (*image);
    }

    void call (int op, void* data, std::size_t size) const {
      using Call = const char* (*)(void*, int, void*, std::size_t);
      static auto invoke =
        reinterpret_cast<Call> (native_symbol ("metal_call"));
      if (auto error = invoke (m_open.device, op, data, size))
        throw std::runtime_error (error);
    }

  public:
    Metal (SDL_Window* window, unsigned width, unsigned height) {
      m_open.window = window;
      m_open.width = width;
      m_open.height = height;
      call (open_device, &m_open, sizeof m_open);
    }
    ~Metal () override {
      call (close_device, nullptr, 0);
    }
    DeviceInfo info () const override {
      return { m_open.backend,
               m_open.adapter,
               m_open.frames,
               m_open.first,
               m_open.limit };
    }
    void capture_region (CaptureRegion region, Done done) override {
      auto context = std::make_unique<Done> (std::move (done));
      Readback p { region, context.get (), __builtin_ftl_callback (complete) };
      call (readback, &p, sizeof p);
      context.release ();
    }
    void capture_frame (Done done) override {
      capture_region ({}, std::move (done));
    }
    std::optional<FrameProgress> frame_progress () const override {
      Progress p {};
      call (progress, &p, sizeof p);
      if (p.available)
        return p.value;
      return std::nullopt;
    }
    bool supports_temporal_denoise (
      std::optional<TemporalSize> size) const override {
      Denoise p { size ? &*size : nullptr, false };
      call (denoise, &p, sizeof p);
      return p.supported;
    }
    std::span<const PassTiming> pass_timings () const override {
      Timings p;
      call (timings, &p, sizeof p);
      for (std::size_t i = 0; i < p.count; ++i) {
        const auto& t = p.entries[i];
        m_timings[i] = { t.label, t.milliseconds, t.temporal_scale };
      }
      return { m_timings.data (), p.count };
    }
#include <methods.inc>
  };
}

namespace moppe::platform::sdl {
  std::uint64_t window_flags () {
    return SDL_WINDOW_METAL;
  }
  std::unique_ptr<nhal::Device>
  create_device (SDL_Window* window, unsigned width, unsigned height) {
    return std::make_unique<nhal::Metal> (window, width, height);
  }
  const nhal::WorldShaders& world_shaders () {
    using Get = const nhal::WorldShaders* (*)();
    return *reinterpret_cast<Get> (native_symbol ("world_msl")) ();
  }
}

namespace moppe::terrain {
  std::unique_ptr<nhal::Device> create_orogeny_device () {
    return std::make_unique<nhal::Metal> (nullptr, 0, 0);
  }
  const OrogenyShaders& orogeny_shaders () {
    using Get = const OrogenyShaders* (*)();
    return *reinterpret_cast<Get> (native_symbol ("terrain_msl")) ();
  }
}
