#include "bridge.hh"

#include <cstdio>

using namespace moppe;
using namespace moppe::nhal;

extern "C" const WorldShaders* world_msl () {
  return &platform::sdl::world_shaders ();
}

extern "C" const terrain::OrogenyShaders* terrain_msl () {
  return &terrain::orogeny_shaders ();
}

extern "C" const char*
metal_call (Device* device, int op, void* data, std::size_t size) noexcept {
  try {
    switch (op) {
    case open_device: {
      if (size != sizeof (Open))
        break;
      auto& p = *static_cast<Open*> (data);
      auto owner =
        p.window ? platform::sdl::create_device (p.window, p.width, p.height)
                 : terrain::create_orogeny_device ();
      const auto info = owner->info ();
      std::snprintf (p.backend, sizeof p.backend, "%s", info.backend.c_str ());
      std::snprintf (p.adapter, sizeof p.adapter, "%s", info.adapter.c_str ());
      p.frames = info.frames_in_flight;
      p.first = info.indices_count_from_first;
      p.limit = info.max_storage_buffer_range;
      p.device = owner.release ();
      return nullptr;
    }
    case close_device:
      delete device;
      return nullptr;
    case readback: {
      if (size != sizeof (Readback))
        break;
      auto p = *static_cast<Readback*> (data);
      device->capture_region (
        p.region, [p] (const Capture& image) { p.done (p.context, &image); });
      return nullptr;
    }
    case progress: {
      if (size != sizeof (Progress))
        break;
      auto& p = *static_cast<Progress*> (data);
      auto status = device->frame_progress ();
      p.available = status.has_value ();
      if (status)
        p.value = *status;
      return nullptr;
    }
    case denoise: {
      if (size != sizeof (Denoise))
        break;
      auto& p = *static_cast<Denoise*> (data);
      p.supported = p.size ? device->supports_temporal_denoise (*p.size)
                           : device->supports_temporal_denoise ();
      return nullptr;
    }
    case timings: {
      if (size != sizeof (Timings))
        break;
      auto& p = *static_cast<Timings*> (data);
      p.count = 0;
      for (const auto& pass : device->pass_timings ()) {
        if (p.count == std::size (p.entries))
          return "Too many Metal pass timings";
        p.entries[p.count++] = { pass.label.c_str (),
                                 pass.milliseconds,
                                 pass.temporal_scale };
      }
      return nullptr;
    }
#include <dispatch.inc>
    }
    return "FTLC Metal bridge: incompatible call layout";
  } catch (const std::exception& e) {
    static thread_local char message[2048];
    std::snprintf (message, sizeof message, "%s", e.what ());
    return message;
  } catch (...) {
    return "FTLC Metal bridge: unknown exception";
  }
}
