#ifndef MOPPE_RENDERER_CORE_INDIRECT_PASS_HH
#define MOPPE_RENDERER_CORE_INDIRECT_PASS_HH

#include <moppe/renderer/core/frame_context.hh>

#include <array>

namespace moppe::nhal::core {
  class ShadowPass;

  // Radiance leaving the terrain, with camera-relative height in alpha.
  // Empty when a world has no terrain material cache.
  struct GroundLight {
    Texture field {};
    plan_position_t origin {};
    static constexpr std::uint32_t side = 256;
    static constexpr meters_t cell = .5f * u::m;
    static constexpr meters_t span = cell * float (side);

    template <class Block>
    void describe (Block& block) const {
      if (field)
        block.set_region (origin, 1.f / span, cell);
    }
  };

  // Diffuse light reflected by the opaque scene. Everything after this
  // pass, including the reflection in water, sees the lit scene.
  class IndirectPass {
  public:
    IndirectPass (FrameContext& frame, ShadowPass& shadow);
    void on_scene_resize ();
    void apply (const render::OpaqueLighting& params, GroundLight ground);

  private:
    void release_rays ();
    bool allocate_rays ();
    void index_ground (Texture field);
    bool intersect (std::uint32_t cols, std::uint32_t rows, Transient settings);
    FrameContext& m_frame;
    ShadowPass& m_shadow;
    Pipeline m_generate, m_index;
    Buffer m_cells;
    Buffer m_queries, m_hits;
    std::uint32_t m_ray_capacity = 0;
    std::size_t m_reported_triangles = 0;
    Pipeline m_gather, m_filter, m_apply;
    Texture m_light;
    Texture m_geometry[2], m_filtered[2];
    std::array<float, 4> m_previous {};
    std::uint32_t m_last_frame = 0;
  };
}

#endif
