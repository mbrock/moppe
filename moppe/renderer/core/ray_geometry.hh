// A small, camera-local triangle scene derived from the opaque casters.
#ifndef MOPPE_RENDERER_CORE_RAY_GEOMETRY_HH
#define MOPPE_RENDERER_CORE_RAY_GEOMETRY_HH

#include <moppe/render/renderer.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

namespace moppe::nhal::core {
  // Retained with the mesh. Keep broad faces in local coordinates so a
  // moving machine and a posed figure need no new proxy or GPU readback.
  class RayProxy {
  public:
    RayProxy () = default;
    RayProxy (const render::IndexedMesh& source,
              const position_t& centre,
              displacement_t half_extent);

    // A small, already simplified solid. Keep every triangle so a ray
    // cannot leak through a facet removed by the general area budget.
    RayProxy (std::span<const displacement_t> offsets,
              std::span<const std::uint16_t> indices,
              render::PackedRgba8 color);

    std::size_t size () const {
      return m_faces.size ();
    }

  private:
    friend class RayGeometry;
    struct Face {
      std::int16_t corner[3][3]; // signed fractions of the cluster's extent
      std::array<std::uint8_t, 3> linear;
    };
    struct Cluster {
      position_t centre;
      displacement_t half;
      std::size_t first, count;
    };
    std::vector<Face> m_faces;
    std::vector<Cluster> m_clusters;
  };

  class RayGeometry final : public render::TrunkCasters {
  public:
    static constexpr std::size_t max_triangles = 10 * 1024;

    static constexpr std::size_t max_trunks = 128;

    void clear ();
    void begin (std::uint32_t frame_index, const position_t& eye);
    // Proxies stay borrowed only until finish(), before the caster list
    // returns to the game. Both output spans then live until the next begin.
    void add (const RayProxy& proxy, const render::MeshTransform& model);
    void trunk (const position_t& root,
                const direction_t& axis,
                meters_t height,
                meters_t radius,
                render::ForestSpecies species) override;
    void finish ();

    std::uint32_t frame_index () const {
      return m_frame;
    }
    std::size_t size () const {
      return m_surfaces.size ();
    }
    // Three tightly packed camera-relative float3s per primitive, metres.
    std::span<const float> positions () const {
      return m_positions;
    }
    // Signed octahedral geometric normal.xy, R8 + 256*G8, B in [0,1].
    // The linear colour is the triangle's mean vertex tint.
    std::span<const std::array<float, 4>> surfaces () const {
      return m_surfaces;
    }

  private:
    void enqueue (const RayProxy& proxy,
                  const render::MeshTransform& model,
                  bool tree);
    struct Instance {
      std::span<const RayProxy::Face> faces;
      Mat4 to_eye;
      square_meters_t distance2;
      std::size_t order;
      bool tree;
    };
    static constexpr auto invalid_frame =
      std::numeric_limits<std::uint32_t>::max ();
    std::uint32_t m_frame = invalid_frame;
    position_t m_eye {};
    std::vector<Instance> m_nearby;
    std::vector<float> m_positions;
    std::vector<std::array<float, 4>> m_surfaces;
  };
}

#endif
