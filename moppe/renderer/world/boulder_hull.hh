#pragma once

#include <moppe/renderer/core/ray_geometry.hh>
#include <moppe/renderer/world/boulder_field.hh>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace moppe::nhal::world {
  // Subdivision keeps the old vertex numbers. The coarse and fine meshes
  // are contiguous in the GPU index buffer. The middle level doubles as
  // secondary-ray geometry. Each new corner stores a + 256*b in w for
  // its parent edge (a,b). The twelve original corners have w = 0.
  struct BoulderTopology {
    BoulderTopology ();
    std::vector<std::array<float, 4>> corners;
    std::vector<std::uint16_t> indices, medium;
  };

  const BoulderTopology& boulder_topology ();

  // In the stone's own frame, before the final translation (and the
  // seasonal snow cap). No dependence on eye position or the world period.
  struct BoulderHull {
    explicit BoulderHull (const render::BoulderInstance& stone);
    std::array<displacement_t, 162> offsets;
    render::PackedRgba8 tint;

    core::RayProxy proxy (bool fine) const;
  };

  // Keep the shape inputs. Position/radius are in metres. Keep identity
  // bits intact even for NaN-shaped seeds.
  struct BoulderSeed {
    std::array<float, 4> centre_radius;
    std::array<float, 3> normal;
    std::uint32_t seed;
    render::RockBed bed {};
  };

  struct LocalStone {
    render::BoulderInstance instance;
    meters_t distance;
    std::unique_ptr<BoulderHull> hull;
    std::optional<core::RayProxy> rays;
    std::unique_ptr<BoulderField> field;
    std::unique_ptr<BoulderField> coarse;
    proportion_t coverage {};
    blend_weight_t transition {};
    const BoulderField* primary () const {
      return field ? field.get () : coarse.get ();
    }
    meters_t range () const {
      return distance - instance.radius;
    }
  };

  // Consider only resident records, including the ones behind the eye.
  // Retain a small working set across frames, never across a tile eviction.
  class BoulderWindow {
  public:
    void begin ();
    void include (std::span<const BoulderSeed> records,
                  const position_t& eye,
                  const plan_extent_t& period,
                  bool outcrops = false);
    void finish (bool trace, bool fields = false);
    std::span<const LocalStone> stones () const {
      return m_stones;
    }
    static constexpr std::size_t capacity = 96;
    static constexpr std::size_t ray_budget = 1920;
    // Leave room for the scene, rays and draws in the 16 MiB frame arena.
    static constexpr std::size_t field_rows =
      (1u << 20) / sizeof (BoulderField::Lane);
    // A block across the road still has a visible foot. Reserve its
    // distance field separately from the centimetre-scale ones by the eye.
    static constexpr meters_t outcrop_radius = .8f * u::m;
    static constexpr meters_t outcrop_reach = 60.f * u::m;
    static constexpr std::size_t outcrop_count = 32;
    static constexpr int coarse_cells = 12;
    static constexpr meters_t min_radius = .12f * u::m;

  private:
    std::vector<LocalStone> m_stones, m_next;
  };
}
