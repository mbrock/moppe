#include <moppe/renderer/world/water_flow.hh>

#include <tests/test.hh>

#include <bit>
#include <vector>

namespace {
  using namespace moppe;
  using namespace moppe::nhal::world;

  // Fetch any of the four corners that a filtered read may need.
  FlowTexel read_flow (std::span<const FlowTexel> table,
                       unsigned width,
                       unsigned x,
                       unsigned z,
                       unsigned dx,
                       unsigned dz) {
    const auto page = (z / 3) * ((width + 2) / 3) + x / 3;
    const auto header = table[page / 8];
    const unsigned mask = unsigned (render::half_to_float (header[2]));
    const unsigned bit = 1u << (page % 8);
    if (!(mask & bit))
      return {};
    constexpr unsigned pitch = flow_width / 4;
    const auto slot = unsigned (render::half_to_float (header[0])) +
                      pitch * unsigned (render::half_to_float (header[1])) +
                      std::popcount (mask & (bit - 1));
    const auto i = 4 * (slot % pitch) + x % 3 + dx;
    const auto j = 4 * (slot / pitch) + z % 3 + dz;
    MOPPE_CHECK (j * flow_width + i < table.size ());
    return table[j * flow_width + i];
  }
}

MOPPE_TEST (sparse_currents_keep_every_bilinear_cell_across_both_seams) {
  // Partial pages, runs of still water, all eight lanes, and enough moving
  // pages for the directory to point across more than one row of slots.
  constexpr unsigned w = 157, h = 89;
  std::vector<FlowTexel> image (w * h);
  for (unsigned z = 0; z < h; ++z)
    for (unsigned x = 0; x < w; ++x)
      if ((x + 5 * z) % 29 < 4 || z < 12)
        image[z * w + x] = { render::float_to_half (float (x)),
                             render::float_to_half (float (z)),
                             render::float_to_half (-0.25f),
                             0 };
  const auto table = compact_flow (image, w, h);
  MOPPE_CHECK (table.size () >= flow_width * 12);
  for (unsigned z = 0; z < h; ++z)
    for (unsigned x = 0; x < w; ++x)
      for (unsigned dz = 0; dz < 2; ++dz)
        for (unsigned dx = 0; dx < 2; ++dx)
          MOPPE_CHECK (read_flow (table, w, x, z, dx, dz) ==
                       image[((z + dz) % h) * w + (x + dx) % w]);
}

MOPPE_TEST (still_water_takes_only_a_directory_even_with_negative_zero) {
  const FlowTexel zero { 0x8000, 0, 0x8000, 0 };
  std::vector<FlowTexel> image (61 * 31, zero);
  const auto table = compact_flow (image, 61, 31);
  MOPPE_CHECK (table.size () == flow_width * 4);
  MOPPE_CHECK (table[0][2] == 0);
  MOPPE_CHECK (read_flow (table, 61, 60, 30, 1, 1) == FlowTexel {});
}

MOPPE_TEST (dense_currents_fall_back_without_returning_a_partial_field) {
  constexpr unsigned size = 1536;
  std::vector<FlowTexel> image (size * size, FlowTexel { 0, 0, 0xb800, 0 });
  MOPPE_CHECK (compact_flow (image, size, size).empty ());
}
