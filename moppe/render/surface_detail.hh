#ifndef MOPPE_RENDER_SURFACE_DETAIL_HH
#define MOPPE_RENDER_SURFACE_DETAIL_HH

#include <moppe/color.hh>
#include <moppe/gfx/math.hh>

#include <cstdint>

namespace moppe::render {
  class Renderer;
  class Texture;

  // Serialized on material vertices only. Keep each sheet's swatches
  // in atlas order. A solid surface shares the same run without sampling
  // its neighbours' maps. Plain leaves the ordinary texture path alone.
  enum class SurfaceDetail : std::uint8_t {
    Plain = 0,
    Solid = 1,
    Skin = 16,
    Hair = 17,
    Linen = 18,
    Twill = 19,
    Leather = 20,
    Canvas = 21,
    Metal = 22,
    Wood = 23,
    // The structural sheet uses two columns and a deeper relief.
    Concrete = 24,
    Zinc = 25
  };

  struct SurfaceTexel {
    DisplayColor tint { 1.f, 1.f, 1.f };
    magnitude_t roughness {}; // relative to the authored finish
    meters_t height {};
    proportion_t cavity = 1.f * proportion[one];
  };

  meters_t surface_period (SurfaceDetail kind);
  bool surface_detail_enabled ();
  // Optional, once per startup. Generates on the loading worker and
  // relinquishes the bytes as soon as the first upload consumes them.
  void preload_surface_detail ();
  const Texture* surface_detail (Renderer& renderer);
  const Texture* structural_detail (Renderer& renderer);
}

#endif
