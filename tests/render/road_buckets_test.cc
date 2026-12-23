#include <moppe/renderer/world/road_buckets.hh>

#include <tests/test.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

MOPPE_TEST (dense_road_buckets_preserve_reach_and_tie_order_across_seams) {
  using namespace moppe;
  // A non-square periodic world. All eight chords visit the first
  // bucket, including two that approach across the map boundary.
  render::TerrainParams land {};
  land.width = 160;
  land.height = 96;
  land.scale = Vec3 (1, 1, 1);
  using Roads = render::Renderer::RoadSetup;
  std::array<std::array<float, 4>, 8 * Roads::rows_per_segment> rows {};
  const auto chord = [&] (unsigned i) -> auto& {
    return rows[i * Roads::rows_per_segment];
  };
  chord (0) = { 154, 9, 161, 8 };
  chord (1) = { 12, 95, 12, 98 };
  chord (2) = { 32, 3, 32, 42 };
  chord (3) = { 4, 33, 6, 40 };
  chord (4) = { 40, 50, 37, 46 };
  chord (5) = { 32, 42, 32, 3 };
  chord (6) = { 7, 3, 36, 37 };
  chord (7) = { 23, 12, 23, 12 };
  // Sixteen directory words followed by a stand-in for the immutable
  // segment and junction data. The adjacent sparse bucket shares a list.
  std::array<std::uint32_t, 26> index { 18, 8, 19, 3, 0, 0, 0, 0,  0,
                                        0,  0, 0,  0, 0, 0, 0, 31, 42,
                                        1,  4, 5,  6, 7, 3, 0, 2 };
  const Roads setup {
    .segment_rows = rows, .index = index, .buckets_x = 4, .buckets_z = 2
  };
  const auto gpu = nhal::world::refine_road_buckets (land, setup);
  MOPPE_CHECK (gpu.size () >= index.size () + 32);
  MOPPE_CHECK (gpu[0] == index.size ());
  MOPPE_CHECK (gpu[1] == 0x80000000u);
  MOPPE_CHECK (std::equal (index.begin () + 2, index.end (), gpu.begin () + 2));
  const auto source = std::span (index).subspan (18);
  bool shorter = false;
  for (int z = 0; z < 48; ++z) {
    for (int x = 0; x < 40; ++x) {
      const auto slot = gpu[0] + 2 * (z / 12 * 4 + x / 10);
      const auto sub = std::span (gpu).subspan (gpu[slot], gpu[slot + 1]);
      shorter |= sub.size () < source.size ();
      auto it = source.begin ();
      for (auto id : sub) {
        it = std::find (it, source.end (), id);
        MOPPE_CHECK (it != source.end ());
        ++it;
      }
      // Sample each segment including both ends and both images. Every
      // point that could win any of the road queries must still be there.
      for (auto id : source) {
        const auto& [ax, az, bx, bz] = chord (id);
        for (int k = 0; k <= 32; ++k) {
          const auto dx = std::remainder (ax + (bx - ax) * k / 32 - x, 160.f);
          const auto dz = std::remainder (az + (bz - az) * k / 32 - z, 96.f);
          if (std::hypot (dx, dz) * u::m <= terrain::RoadSurface::reach)
            MOPPE_CHECK (std::ranges::find (sub, id) != sub.end ());
        }
      }
    }
  }
  MOPPE_CHECK (shorter);

  // A small map or quiet bucket uses the supplied buffer unchanged.
  land.width = 64;
  MOPPE_CHECK (nhal::world::refine_road_buckets (land, setup).empty ());
  land.width = 160;
  index[1] = 4;
  MOPPE_CHECK (nhal::world::refine_road_buckets (land, setup).empty ());
}
