// Real-device coverage of the NHAL closest-hit contract. No native handles
// or shader compiler are needed to consume the result on the GPU.
#include <moppe/nhal/nhal.hh>

#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace moppe::nhal {
  namespace {
    // Raw GPU records, exactly as defined by RayQueryDesc.
    using Vertex = std::array<float, 3>;
    using Ray = std::array<float, 8>;
    using Hit = std::array<float, 4>;

    constexpr Ray rays[] = {
      { -.75f, .1f, .1f, .01f, 1, 0, 0, 3 }, // nearest of two
      { .45f, .36f, .48f, .01f, 1, 0, 0, 3 },
      { -.75f, .1f, .1f, .01f, 1, 0, 0, .9f }, // far clip
      { -.75f, .1f, .1f, 0, 0, 0, 0, 0 },      // inactive
      { 1.75f, .1f, .1f, .01f, -1, 0, 0, 3 },  // opposite side
      { -.75f, .1f, .1f, 1.1f, 1, 0, 0, 3 },   // near clip
      { 0, .75f, .75f, .01f, 1, 0, 0, 3 },     // outside triangle
    };

    void check (bool ok, const char* message) {
      if (!ok)
        throw std::runtime_error (message);
    }

    void check_hit (const Hit& hit, const Hit& expected) {
      for (unsigned i = 0; i < hit.size (); ++i)
        if (expected[0] >= 0 || i == 0 || i == 3)
          check (std::abs (hit[i] - expected[i]) < 1e-5f,
                 "NHAL ray hit differs in t, u, v or primitive");
    }
  }

  void test_ray_query (Device& device) {
    if (!device.supports_ray_query ())
      return;
    constexpr std::uint32_t count = std::size (rays);
    const auto source = device.create_buffer ({ sizeof rays });
    const auto flights = device.info ().frames_in_flight;
    std::vector<Buffer> outputs (2 * flights + 2);
    for (unsigned i = 0; i < outputs.size (); ++i) {
      const bool consume = i % 2;
      outputs[i] = device.create_buffer (
        { count * sizeof (Hit), Memory::device, buffer_storage_write });
      check (device.begin_frame (), "NHAL ray test failed to begin frame");
      if (!consume)
        device.copy_to_buffer (source, 0, device.upload<Ray> (rays));

      // The first two hits from the previous frame are themselves a ray:
      // (1, .1, .1, 0) and (.8, .36, .48, 1). Read them directly on the
      // GPU against a moving plane, with no CPU wait or re-upload.
      const auto x = consume ? 1.2f + .2f * ((i / 2) % 3) : .25f;
      std::vector<Vertex> vertices { { x, 0, 0 },     { x, 1, 0 },
                                     { x, 0, 1 },     { 1.25f, 0, 0 },
                                     { 1.25f, 1, 0 }, { 1.25f, 0, 1 } };
      if (consume)
        vertices.resize (3);
      // Force growth as each slot is reused with work still in flight.
      if (i >= flights)
        for (int j = 0; j < 256; ++j) {
          vertices.push_back ({ 2.f + j, 2, 0 });
          vertices.push_back ({ 2.f + j, 3, 0 });
          vertices.push_back ({ 2.f + j, 2, 1 });
        }
      RayQueryDesc batch { device.upload<Vertex> (vertices),
                           std::uint32_t (vertices.size () / 3),
                           consume ? outputs[i - 1] : source,
                           outputs[i],
                           consume ? 1u : count };
      if (!i) {
        auto empty = batch;
        empty.triangle_count = 0;
        check (!device.trace_rays (empty), "NHAL accepted an empty scene");
        auto truncated = batch;
        --truncated.positions.size;
        check (!device.trace_rays (truncated), "NHAL read past the upload");
        auto too_many = batch;
        ++too_many.ray_count;
        check (!device.trace_rays (too_many), "NHAL exceeded ray capacity");
        auto alias = batch;
        alias.hits = alias.rays;
        check (!device.trace_rays (alias), "NHAL accepted overlapping rays");
      }
      check (device.trace_rays (batch), "NHAL ray query was rejected");
      device.end_frame ();
    }

    for (unsigned i = 0; i < outputs.size (); ++i) {
      std::array<Hit, count> hits;
      device.read_buffer (
        outputs[i], 0, std::as_writable_bytes (std::span (hits)));
      if (i % 2) {
        const auto t = .25f * (1 + (i / 2) % 3);
        check_hit (hits[0], { t, .1f + .36f * t, .1f + .48f * t, 0 });
      } else {
        check_hit (hits[0], { 1, .1f, .1f, 0 });
        check_hit (hits[1], { .8f, .36f, .48f, 1 });
        check_hit (hits[2], { -1, 0, 0, -1 });
        check_hit (hits[3], { -1, 0, 0, -1 });
        check_hit (hits[4], { .5f, .1f, .1f, 1 });
        check_hit (hits[5], { 2, .1f, .1f, 1 });
        check_hit (hits[6], { -1, 0, 0, -1 });
      }
      device.destroy (outputs[i]);
    }
    device.destroy (source);
  }
}
