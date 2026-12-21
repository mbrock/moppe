#include <moppe/terrain/channel_beds.hh>

#include <algorithm>
#include <array>

namespace moppe::terrain {
  ChannelBeds::ChannelBeds (const RiverNetwork& rivers,
                            const WaterSheets& water,
                            std::span<const SurfaceElevation> coarse) {
    const auto& levels = spatial::get<surface_elevation> (water);
    const auto& flow = spatial::get<water_velocity> (water);
    if (rivers.reaches.empty () || levels.size () != coarse.size () ||
        flow.size () != coarse.size ())
      return;
    m_flowing.resize ((coarse.size () + 63) / 64);
    for (const auto& reach : rivers.reaches)
      for (const auto cell : reach.cells) {
        const auto i = cell.value;
        if (i < coarse.size () && levels[i] > coarse[i] &&
            flow[i] != WaterVelocity::zero ())
          m_flowing[i / 64] |= std::uint64_t { 1 } << (i % 64);
      }
  }

  // The water sheet is bilinear. A bicubic crest or a locally conservative
  // erosion correction can rise right through it, even with exact block
  // averages. Limit uplift to gravel scale in a running channel. The
  // erosion pass may already have cut a deeper bed. Never fill it in:
  // centre taps straddle the thalweg and average its banks into it.
  // Read across tile boundaries from the same immutable field so
  // installing another tile cannot change an already visible river.
  void ChannelBeds::shape (const TerrainDomain& domain,
                           std::span<const SurfaceElevation> coarse,
                           const TileBounds& tile,
                           std::size_t factor,
                           std::span<SurfaceElevation> heights) const {
    if (m_flowing.empty () || m_flowing.size () != (domain.size () + 63) / 64 ||
        coarse.size () != domain.size () || factor == 0 ||
        heights.size () !=
          tile.coarse_width * tile.coarse_height * factor * factor)
      return;
    const auto active = [&] (std::size_t i) {
      return (m_flowing[i / 64] >> (i % 64)) & 1u;
    };
    const auto width = tile.coarse_width * factor;
    for (std::size_t z = 0; z < tile.coarse_height; ++z)
      for (std::size_t x = 0; x < tile.coarse_width; ++x) {
        const TerrainIndex at { tile.origin_x + x, tile.origin_z + z };
        std::array<std::size_t, 9> taps;
        bool near = false;
        for (int j = 0; j < 9; ++j) {
          taps[j] = domain.offset (domain.shifted (at, j % 3 - 1, j / 3 - 1));
          near |= active (taps[j]) != 0;
        }
        if (!near)
          continue;
        for (std::size_t j = 0; j < factor; ++j)
          for (std::size_t i = 0; i < factor; ++i) {
            const auto dx = (float (i) + .5f) / float (factor) - .5f;
            const auto dz = (float (j) + .5f) / float (factor) - .5f;
            const int a = (dx < 0.f ? 0 : 1) + (dz < 0.f ? 0 : 3);
            const auto u0 = dx < 0.f ? dx + 1.f : dx;
            const auto v = dz < 0.f ? dz + 1.f : dz;
            const auto blend = [&] (const auto& get) {
              const auto nw = get (taps[a]);
              const auto sw = get (taps[a + 3]);
              const auto top = nw + u0 * (get (taps[a + 1]) - nw);
              const auto bottom = sw + u0 * (get (taps[a + 4]) - sw);
              return top + v * (bottom - top);
            };
            // A quarter-cell tessellation blends two diagonal wet
            // corners with at least half the total weight on centre.
            // Protect that thread and keep full detail away from it.
            const auto influence =
              blend ([&] (auto k) { return float (active (k)); });
            if (influence <= .06f)
              continue;
            const auto level = blend ([&] (auto k) { return coarse[k]; });
            auto& fine = heights[(z * factor + j) * width + x * factor + i];
            const auto t = std::min (1.f, (influence - .06f) / .31f);
            const auto bed = std::min (fine, level + .04f * u::m);
            fine = fine + (t * t * (3.f - 2.f * t)) * (bed - fine);
          }
      }
  }
}
