#include <moppe/nhal/shader_units.hh>
#include <moppe/terrain/gpu_evolution.hh>

#include <tests/test.hh>

#include <orogeny_grids.hh>

#include <array>
#include <bit>
#include <cstdint>
#include <span>

MOPPE_TEST (orogeny_checks_the_largest_storage_binding_before_allocation) {
  using namespace moppe;
  constexpr auto desktop = 4096u * 4096u;
  nhal::DeviceInfo info;
  MOPPE_CHECK (terrain::orogeny_storage_fits (info, desktop));
  info.max_storage_buffer_range = 128u << 20;
  MOPPE_CHECK (terrain::orogeny_storage_fits (info, 2048u * 2048u));
  MOPPE_CHECK (!terrain::orogeny_storage_fits (info, desktop));
  info.max_storage_buffer_range = (256u << 20) - 1;
  MOPPE_CHECK (!terrain::orogeny_storage_fits (info, desktop));
  ++info.max_storage_buffer_range;
  MOPPE_CHECK (terrain::orogeny_storage_fits (info, desktop));
}

// Exercise the indirect dispatch writer with lists as large as the
// desktop world without allocating a 4096-square terrain in CI.
MOPPE_TEST (orogeny_buckets_fit_portable_dispatch_dimensions) {
  using namespace moppe;
  namespace grids = nhal::shaders::orogeny_grids;

  constexpr std::uint32_t limit = 65535u * 128u;
  constexpr std::array counts { 0u,       1u,        128u,     129u,
                                limit,    limit + 1, 1u << 23, (1u << 23) + 1,
                                1u << 24, 1u << 26 };
  using Arguments = std::array<std::uint32_t, 4>;
  std::array<Arguments, counts.size ()> args;
  // Poison y to catch an old tall dispatch reused by a shorter list.
  args.fill ({ 0, 2048, 1, 0 });

  auto gpu = terrain::create_orogeny_device ();
  const auto pipeline = gpu->create_compute_pipeline (
    { &grids::program, terrain::orogeny_shaders ().orogeny_grids, "grids" });
  const auto meta =
    gpu->create_buffer ({ sizeof counts }, std::as_bytes (std::span (counts)));
  const auto table = gpu->create_buffer (
    { sizeof args, nhal::Memory::device, nhal::buffer_storage_write },
    std::as_bytes (std::span (args)));
  grids::Params params {};
  params.grid[2] = std::bit_cast<float> (std::uint32_t (counts.size ()));
  MOPPE_CHECK (gpu->begin_frame ());
  gpu->begin_compute_pass ("bucket grids");
  gpu->set_pipeline (pipeline);
  gpu->set_uniforms (0, params);
  gpu->set_buffer (1, meta);
  gpu->set_buffer (2, table);
  gpu->dispatch (1);
  gpu->end_compute_pass ();
  gpu->end_frame ();
  gpu->read_buffer (table, 0, std::as_writable_bytes (std::span (args)));
  gpu->destroy (table);
  gpu->destroy (meta);
  gpu->destroy (pipeline);

  for (std::size_t i = 0; i < counts.size (); ++i) {
    const auto [x, y, z, pad] = args[i];
    MOPPE_CHECK (x <= 65535 && y <= 65535 && z == 1 && pad == 0);
    const auto cells = counts[i];
    if (cells <= limit) {
      MOPPE_CHECK (x == (cells + 127) / 128 && y == 1);
    } else {
      MOPPE_CHECK (x * 128 == 8192);
      MOPPE_CHECK (y == (cells + 8191) / 8192);
    }
  }
}
