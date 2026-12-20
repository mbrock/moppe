#include <moppe/nhal/nhal.hh>
#include <moppe/quantities.hh>

#include <ground_cells.hh>
#include <ground_probe.hh>

#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

namespace moppe::nhal {
  namespace {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wc23-extensions"
#ifdef __APPLE__
    constexpr char index_code[] = {
#embed "ground_cells.compute.metal"
      , 0
    };
    constexpr char probe_code[] = {
#embed "ground_probe.compute.metal"
      , 0
    };
    StageCode stage (const char* code) {
      return { code, {} };
    }
#else
    alignas (4) constexpr unsigned char index_code[] = {
#embed "ground_cells.compute.spv"
    };
    alignas (4) constexpr unsigned char probe_code[] = {
#embed "ground_probe.compute.spv"
    };
    template <std::size_t N>
    StageCode stage (const unsigned char (&code)[N]) {
      static_assert (N % 4 == 0);
      return { {},
               {},
               { reinterpret_cast<const std::uint32_t*> (code), N / 4 } };
    }
#endif
#pragma clang diagnostic pop

    // Packed query in the same metres as the game. The height bias
    // of three centimetres belongs to the terrain intersection.
    using GroundProbeLane = std::array<float, 4>;
    struct Query {
      GroundProbeLane start;
      GroundProbeLane direction_and_limit;
    };
    using mp_units::si::metre;
    constexpr auto d = std::numbers::sqrt2_v<float> / 2;
    constexpr meters_t pitch = .5f * metre;
    constexpr meters_t diagonal = pitch * std::numbers::sqrt2_v<float>;
    struct Sample {
      meters_t crossing {};
      mp_units::quantity<proportion[mp_units::one], float> interior {};
    };
    constexpr auto blocked = 1.f * proportion[mp_units::one];
    constexpr Query probes[] = {
      // A low obstacle between distant ray samples, and a closer mesh.
      { { 4.25f, .97f, 9.25f, 0 }, { 1, 0, 0, 19 } },
      { { 4.25f, .97f, 9.25f, 0 }, { 1, 0, 0, 15.5f } },
      // A headlight can travel further than the diffuse ray.
      { { .25f, .97f, 9.25f, 0 }, { 1, 0, 0, 48 } },
      // The line enters and leaves one bilinear saddle. Travel both
      // ways, crossing a block corner exactly.
      { { 60.25f, .72f, 60.25f, 0 }, { d, 0, d, 19 } },
      { { 60.75f, .72f, 60.75f, 0 }, { -d, 0, -d, 19 } },
      // Start inside. Ignore the exit, take the following entry.
      { { 70.25f, -.78f, 70.25f, 0 }, { d, 0, d, 19 } },
      // Vertical near hit, open sky and a parallel ray over level ground.
      { { 81, .07f, 81, 0 }, { 0, -1, 0, 19 } },
      { { 81, .07f, 81, 0 }, { 0, 1, 0, 19 } },
      { { 81, .07f, 81, 0 }, { 0, 0, -1, 48 } },
      // Enter from outside while grazing a grid line. A rounded
      // crossing must never walk backwards to a hit before the edge.
      { { 132.25f, .065f, 76.25f, 0 }, { -.93579f, -.35256f, -1.e-8f, 48 } },
      { { -.75f, .97f, 8.25f, 0 }, { 1, 0, 0, 48 } },
      // One centimetre inside, point into the bed and out again.
      { { 81, -.04f, 81, 0 }, { 0, -1, 0, 19 } },
      { { 81, -.04f, 81, 0 }, { 0, 1, 0, 19 } },
      // Horizontal but pointing into a slope or away from it.
      { { 20, .96f, 9.25f, 0 }, { 1, 0, 0, 19 } },
      { { 20, .96f, 9.25f, 0 }, { -1, 0, 0, 19 } },
      // Neither a deep origin nor a point outside the field.
      { { 81, -1, 81, 0 }, { 0, -1, 0, 19 } },
      { { -.75f, -.04f, 8.25f, 0 }, { 0, -1, 0, 19 } },
    };
    constexpr Sample expected[] { { 15.75f * metre },
                                  {},
                                  { 19.75f * metre },
                                  { .25f * diagonal },
                                  { .25f * diagonal },
                                  { .75f * diagonal },
                                  { .1f * metre },
                                  {},
                                  {},
                                  {},
                                  { 20.75f * metre },
                                  { {}, blocked },
                                  {},
                                  { {}, blocked },
                                  {},
                                  {},
                                  {} };
    static_assert (sizeof (Sample) == 2 * sizeof (float) &&
                   std::is_trivially_copyable_v<Sample>);
    static_assert (std::size (probes) == std::size (expected));
  }

  void test_ground_rays (Device& device) {
    const auto index = device.create_compute_pipeline (
      { &shaders::ground_cells::program, stage (index_code), "ground cells" });
    const auto probe = device.create_compute_pipeline (
      { &shaders::ground_probe::program, stage (probe_code), "terrain rays" });
    const auto field =
      device.create_texture ({ 256, 256, Format::rgba32_float, usage_sampled });
    std::vector<GroundProbeLane> grid (256 * 256);
    for (int z = 10; z < 40; ++z)
      grid[z * 256 + 40][3] = 2;
    grid[121 * 256 + 120][3] = grid[120 * 256 + 121][3] = 2;
    grid[141 * 256 + 140][3] = grid[140 * 256 + 141][3] = -2;
    device.write_texture (field, std::as_bytes (std::span (grid)));

    const auto cells = device.create_buffer (
      { .size = (256 * 256 + 32 * 32) * sizeof (GroundProbeLane),
        .usage = buffer_storage_write });
    const auto input = device.create_buffer (
      { sizeof probes }, std::as_bytes (std::span (probes)));
    const auto output = device.create_buffer (
      { .size = sizeof expected, .usage = buffer_storage_write });
    if (!device.begin_frame ())
      throw std::runtime_error ("NHAL terrain rays failed to begin frame");
    device.begin_compute_pass ("build terrain cells");
    device.set_pipeline (index);
    device.set_texture (0, field);
    device.set_buffer (1, cells);
    device.dispatch (32, 33);
    device.end_compute_pass ();
    device.begin_compute_pass ("test terrain rays");
    device.set_pipeline (probe);
    device.set_buffer (0, cells);
    device.set_buffer (1, input);
    device.set_buffer (2, output);
    device.dispatch (std::size (probes), 1);
    device.end_compute_pass ();
    device.end_frame ();
    std::array<Sample, std::size (probes)> hits;
    device.read_buffer (output, 0, std::as_writable_bytes (std::span (hits)));
    device.destroy (output);
    device.destroy (input);
    device.destroy (cells);
    device.destroy (field);
    device.destroy (probe);
    device.destroy (index);
    constexpr meters_t tolerance = .00001f * metre;
    for (unsigned i = 0; i < hits.size (); ++i)
      if (!(hits[i].crossing > expected[i].crossing - tolerance &&
            hits[i].crossing < expected[i].crossing + tolerance &&
            hits[i].interior == expected[i].interior))
        throw std::runtime_error (
          "Terrain ray " + std::to_string (i) + " returned " +
          std::to_string (hits[i].crossing.numerical_value_in (metre)) +
          " m, interior " +
          std::to_string (hits[i].interior.numerical_value_in (mp_units::one)));
  }
}
