// Boulders pass: glacial boulder records, subdivided icosahedron topology,
// compute visibility culling, scene drawing, and near-cascade shadow casting.
#ifndef MOPPE_RENDERER_WORLD_BOULDERS_PASS_HH
#define MOPPE_RENDERER_WORLD_BOULDERS_PASS_HH

#include <moppe/renderer/core/shadow_pass.hh>

#include <cstdint>
#include <span>

namespace moppe::nhal::world {
  struct RockCullJob {
    Transient uniforms {};
    Buffer candidates {};
    Buffer arguments {};
    std::uint32_t groups = 0;
    bool shadow = false;
    bool active = false;
  };

  class BouldersPass {
  public:
    BouldersPass (core::FrameContext& frame, core::ShadowPass& shadow);

    void set_boulders (const render::BoulderSetup& setup,
                       std::span<const render::BoulderInstance> instances);

    RockCullJob
    prepare_cull (const Mat4& view, const Vec3& eye, float height, bool shadow);
    void dispatch_cull (const RockCullJob& job);

    void draw_boulders (Texture terrain_ground);
    void draw_shadow_cascade (const Transient& caster_block);

    bool has_boulders () const {
      return m_count > 0;
    }

  private:
    core::FrameContext& m_frame;
    core::ShadowPass& m_shadow;

    Pipeline m_draw, m_shadow_pipeline, m_cull;
    Buffer m_records, m_candidates, m_arguments, m_shadow_candidates,
      m_shadow_arguments, m_corners, m_faces, m_indices;
    std::uint32_t m_count = 0;
    float m_period[2] {};
    Transient m_block, m_shadow_block;
  };
}

#endif
