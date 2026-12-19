#pragma once

#include <cstdint>
#include <span>

namespace moppe::render {
  class Renderer;
}

namespace moppe::game {
  struct BucketWaterDrop;
  struct FrameView;
  struct WaterPacket;
  struct WaterSplash;

  void draw_water_spray (render::Renderer&,
                         const FrameView&,
                         std::span<const WaterPacket>,
                         std::span<const WaterSplash>,
                         std::uint64_t motion);
  void draw_water_spray (render::Renderer&,
                         const FrameView&,
                         std::span<const BucketWaterDrop>,
                         std::span<const WaterSplash>,
                         std::uint64_t motion);
}
