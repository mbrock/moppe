#pragma once

#include <moppe/render/texture_pixels.hh>
#include <moppe/spatial/large_allocator.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace moppe::nhal::world {
  using FlowTexel = std::array<std::uint16_t, 4>;
  inline constexpr unsigned flow_width = 2048;

  // A 4x4 page covers 3x3 interpolation cells. Carry the positive edges,
  // including across the world seam, so one filtered read always suffices.
  // Eight pages share a directory texel: first slot (x, y), occupied bits.
  // Empty pages are exactly still. All three integers fit exactly in half.
  // See water-current in terrain.lisp for the inverse.
  inline spatial::LargeVector<FlowTexel>
  compact_flow (std::span<const FlowTexel> source, unsigned w, unsigned h) {
    if (!w || !h || w > 4096 || h > 4096 || source.size () != w * h)
      return {};
    constexpr unsigned pitch = flow_width / 4;
    constexpr unsigned strip = flow_width * 4;
    const unsigned cols = (w + 2) / 3;
    const unsigned pages = cols * ((h + 2) / 3);
    const unsigned groups = (pages + 7) / 8;
    unsigned next = ((groups + strip - 1) / strip) * pitch;
    spatial::LargeVector<FlowTexel> table;
    table.reserve (flow_width * flow_width);
    table.resize (next * 16);
    for (unsigned group = 0; group < groups; ++group) {
      const auto first = next;
      unsigned mask = 0;
      for (unsigned lane = 0; lane < 8; ++lane) {
        const auto page = 8 * group + lane;
        if (page >= pages)
          break;
        const unsigned x = 3 * (page % cols), y = 3 * (page / cols);
        FlowTexel tile[16];
        unsigned moving = 0;
        for (unsigned j = 0; j < 4; ++j) {
          const auto* row = source.data () + ((y + j) % h) * w;
          for (unsigned i = 0; i < 4; ++i) {
            const auto v = row[x + i < w ? x + i : (x + i) % w];
            moving |= v[0] | v[1] | v[2];
            tile[j * 4 + i] = v;
          }
        }
        if (!(moving & 0x7fffu)) // also omit negative zero
          continue;
        // A particularly dense world uses the usual area-filtered field.
        if (next == pitch * pitch)
          return {};
        if (next % pitch == 0)
          table.resize (table.size () + strip);
        mask |= 1u << lane;
        auto* to = table.data () + (next / pitch) * strip + (next % pitch) * 4;
        for (unsigned j = 0; j < 4; ++j)
          std::copy_n (tile + j * 4, 4, to + j * flow_width);
        ++next;
      }
      table[group] = { render::float_to_half (float (first % pitch)),
                       render::float_to_half (float (first / pitch)),
                       render::float_to_half (float (mask)),
                       0 };
    }
    return table;
  }
}
