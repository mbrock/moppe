#include <atelier/flight/shaders.hh>

#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc23-extensions"
#endif

namespace moppe::flight {
  namespace {
#include <flight_stages.inc>
#include <genesis_stages.inc>

#ifdef __APPLE__
    nhal::StageCode stage (const char* code) {
      return { .msl = code };
    }
#else
    template <std::size_t N>
    nhal::StageCode stage (const unsigned char (&bytes)[N]) {
      static_assert (N % 4 == 0);
      return { .spirv = { reinterpret_cast<const std::uint32_t*> (bytes),
                          N / 4 } };
    }
#endif
  }

  const Shaders& shaders () {
    static const Shaders result {
      { stage (alpine_vertex), stage (alpine_fragment) },
      { stage (alpine_sun_vertex) },
      { stage (inlet_vertex), stage (inlet_fragment) },
      { stage (vault_vertex), stage (vault_fragment) },
      { stage (reveal_vertex), stage (reveal_fragment) },
      { stage (hiker_vertex), stage (hiker_fragment) },
      { stage (hiker_sun_vertex) },
      { stage (genesis_terrain_vertex),
        stage (genesis_terrain_fragment),
        stage (genesis_sky_vertex),
        stage (genesis_sky_fragment) }
    };
    return result;
  }
}
